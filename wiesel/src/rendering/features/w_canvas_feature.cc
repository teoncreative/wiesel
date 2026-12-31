
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "rendering/features/w_canvas_feature.h"

#include "rendering/w_pipeline.h"
#include "rendering/w_renderer.h"
#include "rendering/w_ui_document_renderer.h"
#include "scene/w_scene.h"
#include "systems/w_canvas_system.h"
#include "ui/w_ui_document.h"

namespace wiesel {

namespace {

constexpr float kBorderWidth = 2.0f;    // in units of the canvas
constexpr float kPreviewHeight = 5.0f;  // of a canvas on the screen, in meters

// The four edges of a canvas in the editor.
struct CanvasBorder {
  glm::vec2 size{0.0f};
  std::array<std::shared_ptr<DescriptorSet>, 4> edges;
};

// What it keeps per camera.
struct CanvasState {
  std::unordered_map<Entity, CanvasBorder> borders;
  GraphInputs drawn;
  GraphInputs input;
  GraphInputs output;
};

// How a canvas stands in the world.
CanvasWorldPushConstant StandInWorld(const entt::registry& registry,
                                     entt::entity entity,
                                     const glm::vec2& view_size) {
  const auto& canvas = registry.get<CanvasComponent>(entity);
  const auto* scaler = registry.try_get<CanvasScalerComponent>(entity);
  const auto* rect = registry.try_get<RectangleTransformComponent>(entity);
  const auto* transform = registry.try_get<TransformComponent>(entity);

  CanvasWorldPushConstant result{};
  result.model_matrix =
      transform ? transform->GetTransformMatrix() : glm::mat4(1.0f);
  if (canvas.render_mode == CanvasRenderMode::WorldSpace) {
    result.canvas_size =
        scaler && scaler->scale_mode == ScaleMode::ScaleWithScreenSize
            ? scaler->reference_resolution
            : (rect ? rect->computed_size : view_size);
    result.world_size =
        result.canvas_size /
        (scaler ? std::max(1.0f, scaler->reference_pixels_per_unit) : 100.0f);
  } else {
    result.canvas_size =
        CanvasSystem::FindPlace(registry, entity, view_size)
            .value_or(CanvasSystem::PlaceIn(registry, entity,
                                            {{0.0f, 0.0f}, view_size}))
            .Size();
    result.world_size = result.canvas_size / result.canvas_size.y;
    result.world_size *= kPreviewHeight;
  }
  return result;
}

CanvasBorder MakeBorder(Renderer& renderer, const glm::vec2& size) {
  const glm::vec4 rects[4] = {
      {0, 0, size.x, kBorderWidth},
      {0, size.y - kBorderWidth, size.x, kBorderWidth},
      {0, 0, kBorderWidth, size.y},
      {size.x - kBorderWidth, 0, kBorderWidth, size.y},
  };
  const auto blank = renderer.GetBlankTexture();
  CanvasBorder border;
  border.size = size;
  for (size_t i = 0; i < border.edges.size(); i++) {
    CanvasElementUniformData element{};
    element.position = {rects[i].x, rects[i].y};
    element.size = {rects[i].z, rects[i].w};
    element.color = {1.0f, 1.0f, 1.0f, 0.5f};
    element.uv_rect = {0, 0, 1, 1};
    auto buffer =
        renderer.CreateUniformBuffer("CanvasFeature border", sizeof(element));
    memcpy(buffer->data_, &element, sizeof(element));
    border.edges[i] = std::make_shared<DescriptorSet>();
    border.edges[i]->SetLayout(renderer.GetDescriptorLayout("CanvasElement"));
    border.edges[i]->AddUniformBuffer(0, buffer);
    border.edges[i]->AddCombinedImageSampler(1, blank->image_view_,
                                             renderer.GetDefaultLinearSampler());
    border.edges[i]->Bake();
  }
  return border;
}

}  // namespace

CanvasFeature::CanvasFeature(std::shared_ptr<Renderer> renderer)
    : renderer_(std::move(renderer)),
      push_constant_(std::make_shared<CanvasWorldPushConstant>()) {
  canvas_pipeline_ = std::make_shared<Pipeline>(PipelineProperties{
      SamplingMode::DISABLED, CullModeNone, false, true, false, false});
  canvas_pipeline_->AddColorAttachment(renderer_->GetSwapChainImageFormat());
  canvas_pipeline_->AddInputLayout(
      renderer_->GetDescriptorLayout("CanvasElement"));
  canvas_pipeline_->AddInputLayout(renderer_->GetDescriptorLayout("Global"));
  canvas_pipeline_->AddShader(renderer_->CreateShader(
      {ShaderTypeVertex, ShaderLangGLSL, "main", ShaderSourceSource,
       "engine://shaders/canvas_world.vert"}));
  canvas_pipeline_->AddShader(renderer_->CreateShader(
      {ShaderTypeFragment, ShaderLangGLSL, "main", ShaderSourceSource,
       "engine://shaders/canvas_image.frag"}));
  canvas_pipeline_->AddPushConstant(push_constant_, VK_SHADER_STAGE_VERTEX_BIT);
  canvas_pipeline_->Bake();

  composite_pipeline_ = std::make_shared<Pipeline>(PipelineProperties{
      SamplingMode::DISABLED, CullModeBack, false, true, false, false});
  composite_pipeline_->AddColorAttachment(renderer_->GetSwapChainImageFormat());
  composite_pipeline_->AddInputLayout(
      renderer_->GetDescriptorLayout("Present"));
  composite_pipeline_->AddShader(renderer_->CreateShader(
      {ShaderTypeVertex, ShaderLangGLSL, "main", ShaderSourceSource,
       "engine://shaders/fullscreen_shader.vert"}));
  composite_pipeline_->AddShader(renderer_->CreateShader(
      {ShaderTypeFragment, ShaderLangGLSL, "main", ShaderSourceSource,
       "engine://shaders/quad_shader.frag"}));
  composite_pipeline_->Bake();
}

void CanvasFeature::AddPasses(RenderGraph& graph,
                              RenderResourceRegistry& registry,
                              RenderContext& ctx) {
  PROFILE_ZONE_SCOPED_N("CanvasFeature::AddPasses");
  CameraResourcePool* pool = &ctx.resources;
  auto& state = ctx.resources.State<CanvasState>();
  auto renderer = renderer_;
  const bool in_editor = ctx.is_external;
  const glm::vec2 view_size = ctx.output_size;

  std::vector<CanvasDocument> documents = UIDocumentRenderer::Collect(
      ctx.scenes, [in_editor](Scene& scene, entt::entity canvas) {
        return in_editor ||
               scene.GetComponent<CanvasComponent>(canvas).render_mode ==
                   CanvasRenderMode::WorldSpace;
      });
  std::vector<Entity> bordered;
  if (in_editor) {
    ctx.scenes.ForEach<CanvasComponent>([&](Scene& scene, entt::entity entity) {
      bordered.push_back({entity, &scene});
    });
  }
  if (documents.empty() && bordered.empty()) {
    return;
  }

  auto declare = [&graph, renderer, view_size](const char* name) {
    return graph.DeclareTransient(
        RGTextureDesc{.name = name,
                      .width = static_cast<uint32_t>(view_size.x),
                      .height = static_cast<uint32_t>(view_size.y),
                      .format = renderer->GetSwapChainImageFormat(),
                      .samples = SamplingMode::DISABLED,
                      .type = AttachmentTextureType::Offscreen,
                      .layer_count = 1,
                      .sampled = true});
  };
  const RGResource drawn = declare("canvas.color");
  const RGResource output = declare("canvas.composite");
  const RGResource input = registry.Get("PipelineOutput");

  const uint32_t draw = graph.AddPass(
      "Canvas", [this, &state, renderer, pool, view_size, documents,
                 bordered](VkCommandBuffer cmd) {
        const std::shared_ptr<DescriptorSet> global =
            pool->GetDescriptor("GlobalDescriptor");
        auto bind = [&](const entt::registry& registry, entt::entity canvas) {
          *push_constant_ = StandInWorld(registry, canvas, view_size);
          canvas_pipeline_->Bind(cmd);
          vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
                                  canvas_pipeline_->layout_, 1, 1,
                                  &global->descriptor_set_, 0, nullptr);
        };
        for (const CanvasDocument& document : documents) {
          bind(document.scene->GetRegistry(), document.canvas);
          renderer->DrawCanvasElement(
              document.scene->GetComponent<UIDocumentRuntime>(document.entity)
                  .offscreen_descriptor,
              cmd);
        }
        for (const Entity& canvas : bordered) {
          bind(canvas.GetScene()->GetRegistry(), canvas.handle());
          CanvasBorder& border = state.borders[canvas];
          if (border.size != push_constant_->canvas_size) {
            border = MakeBorder(*renderer, push_constant_->canvas_size);
          }
          for (const std::shared_ptr<DescriptorSet>& edge : border.edges) {
            renderer->DrawCanvasElement(edge, cmd);
          }
        }
      });
  UIDocumentRenderer::Read(graph, draw, documents);
  graph.PassWritesColor(draw, drawn);
  graph.SetPassViewport(draw, view_size);
  graph.SetPassClearColor(draw, {0, 0, 0, 0});

  const uint32_t composite = graph.AddPass(
      "Canvas Composite", [this, &state, renderer](VkCommandBuffer) {
        composite_pipeline_->Bind();
        renderer->DrawFullscreen(composite_pipeline_, {state.input.set()});
        renderer->DrawFullscreen(composite_pipeline_, {state.drawn.set()});
      });
  graph.PassReadsTexture(composite, input);
  graph.PassReadsTexture(composite, drawn);
  graph.PassWritesColor(composite, output);
  graph.SetPassViewport(composite, view_size);
  graph.SetPassClearColor(composite, {0, 0, 0, 0});
  graph.SetPassResolveFn(
      composite, [&state, renderer, pool, input, drawn, output](RenderGraph& g) {
        const auto layout = renderer->GetDescriptorLayout("Present");
        const auto sampler = renderer->GetDefaultLinearSampler();
        state.input.Update(layout, sampler, {g.GetTexture(input)});
        state.drawn.Update(layout, sampler, {g.GetTexture(drawn)});
        SetPipelineOutput(*pool, *renderer, state.output,
                          g.GetTexture(output));
      });
  registry.Register("PipelineOutput", output);
}

}  // namespace wiesel
