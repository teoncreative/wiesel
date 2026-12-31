//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "rendering/w_ui_document_renderer.h"

#include <RmlUi/Core.h>

#include "rendering/w_renderer.h"
#include "scene/w_scene.h"
#include "systems/w_canvas_system.h"
#include "ui/w_ui_document.h"
#include "ui/w_ui_manager.h"
#include "w_engine.h"

namespace wiesel {

UIDocumentRenderer::UIDocumentRenderer(std::shared_ptr<Renderer> renderer)
    : renderer_(std::move(renderer)),
      graph_(std::make_unique<RenderGraph>(*renderer_)) {}

void UIDocumentRenderer::Render(MultiScene& scenes, const glm::vec2& view_size,
                                bool all_canvases) {
  PROFILE_ZONE_SCOPED_N("UIDocumentRenderer::Render");
  graph_->Clear();
  bool any = false;
  scenes.ForEach<UIDocumentComponent, UIDocumentRuntime,
                 RectangleTransformComponent>([&](Scene& scene,
                                                  entt::entity entity) {
    entt::registry& registry = scene.GetRegistry();
    auto& runtime = registry.get<UIDocumentRuntime>(entity);
    const glm::vec2 size =
        registry.get<RectangleTransformComponent>(entity).computed_size;
    const entt::entity canvas = CanvasSystem::FindCanvas(registry, entity);
    if (!registry.get<UIDocumentComponent>(entity).visible ||
        !runtime.rml_context || !runtime.rml_document || size.x < 1 ||
        size.y < 1 || canvas == entt::null) {
      return;
    }
    std::optional<CanvasPlace> place =
        CanvasSystem::FindPlace(registry, canvas, view_size);
    if (!place) {
      const bool in_world = registry.get<CanvasComponent>(canvas).render_mode ==
                            CanvasRenderMode::WorldSpace;
      if (!in_world && !all_canvases) {
        return;
      }
      place =
          CanvasSystem::PlaceIn(registry, canvas, {{0.0f, 0.0f}, view_size});
    }
    Prepare(scene, entity, place->scale);

    const glm::vec2 pixels = runtime.offscreen_size;
    Rml::Context* context = runtime.rml_context;
    const uint32_t pass =
        graph_->AddPass("UI Document", [pixels, context](VkCommandBuffer cmd) {
          Engine::ui_manager().GetRenderInterface()->RenderToTexture(
              cmd, context, pixels);
        });
    graph_->PassWritesColor(
        pass, graph_->ImportTexture("UIDocument", runtime.offscreen_texture));
    graph_->PassWritesDepth(pass,
                            graph_->ImportTexture("UIDocumentStencil",
                                                  runtime.offscreen_stencil));
    graph_->SetPassViewport(pass, pixels);
    graph_->SetPassClearColor(pass, {0, 0, 0, 0});
    any = true;
  });
  if (any) {
    graph_->Compile();
    graph_->Execute(renderer_->GetCommandBuffer().handle_);
  }
}

void UIDocumentRenderer::Prepare(Scene& scene, entt::entity entity,
                                 float scale) {
  auto& runtime = scene.GetComponent<UIDocumentRuntime>(entity);
  const auto& rect = scene.GetComponent<RectangleTransformComponent>(entity);

  // As many pixels as it covers on the screen, so that it stays sharp.
  const glm::vec2 pixels =
      glm::max(glm::floor(rect.computed_size * scale), glm::vec2(1.0f));
  if (!runtime.offscreen_texture || runtime.offscreen_size != pixels) {
    const uint32_t width = static_cast<uint32_t>(pixels.x);
    const uint32_t height = static_cast<uint32_t>(pixels.y);
    runtime.offscreen_texture = renderer_->CreateAttachmentTexture(
        {width, height, AttachmentTextureType::Offscreen, 1,
         renderer_->GetSwapChainImageFormat(), SamplingMode::DISABLED, true});
    runtime.offscreen_stencil = renderer_->CreateAttachmentTexture(
        {width, height, AttachmentTextureType::DepthStencil, 1,
         renderer_->FindDepthStencilFormat(), SamplingMode::DISABLED, false});
    runtime.offscreen_ubo = renderer_->CreateUniformBuffer(
        "UIDocumentRenderer element", sizeof(CanvasElementUniformData));
    runtime.offscreen_descriptor = std::make_shared<DescriptorSet>();
    runtime.offscreen_descriptor->SetLayout(
        renderer_->GetDescriptorLayout("CanvasElement"));
    runtime.offscreen_descriptor->AddUniformBuffer(0, runtime.offscreen_ubo);
    runtime.offscreen_descriptor->AddCombinedImageSampler(
        1, runtime.offscreen_texture->image_views_[0],
        renderer_->GetDefaultLinearSampler());
    runtime.offscreen_descriptor->Bake();
    runtime.offscreen_size = pixels;
  }

  runtime.rml_context->SetDimensions(Rml::Vector2i(
      static_cast<int>(pixels.x), static_cast<int>(pixels.y)));
  // Sizes in dp are units of the canvas.
  runtime.rml_context->SetDensityIndependentPixelRatio(scale);
  runtime.data_model.Flush();
  runtime.rml_context->Update();

  CanvasElementUniformData element{};
  element.position = rect.computed_position;
  element.size = rect.computed_size;
  element.color = {1, 1, 1, 1};
  element.uv_rect = {0, 0, 1, 1};
  element.premultiplied = 1.0f;
  memcpy(runtime.offscreen_ubo->data_, &element, sizeof(element));
}

std::vector<CanvasDocument> UIDocumentRenderer::Collect(
    MultiScene& scenes,
    const std::function<bool(Scene&, entt::entity canvas)>& wanted) {
  std::vector<CanvasDocument> documents;
  scenes.ForEach<UIDocumentComponent, UIDocumentRuntime,
                 RectangleTransformComponent>([&](Scene& scene,
                                                  entt::entity entity) {
    entt::registry& registry = scene.GetRegistry();
    const entt::entity canvas = CanvasSystem::FindCanvas(registry, entity);
    if (canvas == entt::null || !wanted(scene, canvas) ||
        !registry.get<UIDocumentComponent>(entity).visible ||
        !registry.get<UIDocumentRuntime>(entity).offscreen_descriptor) {
      return;
    }
    documents.push_back(
        {&scene, entity, canvas,
         registry.get<RectangleTransformComponent>(entity).draw_order});
  });
  std::ranges::stable_sort(documents, {}, &CanvasDocument::draw_order);
  return documents;
}

void UIDocumentRenderer::Read(RenderGraph& graph, uint32_t pass,
                              const std::vector<CanvasDocument>& documents) {
  for (const CanvasDocument& document : documents) {
    graph.PassReadsTexture(
        pass,
        graph.ImportTexture(
            "UIDocument",
            document.scene->GetComponent<UIDocumentRuntime>(document.entity)
                .offscreen_texture));
  }
}

}  // namespace wiesel
