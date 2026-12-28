
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "rendering/features/w_reflection_feature.h"
#include "rendering/w_pipeline.h"
#include "rendering/w_renderer.h"
#include "scene/w_scene.h"

namespace wiesel {

void ReflectionFeature::Inputs::Update(
    const std::shared_ptr<DescriptorSetLayout>& layout,
    const std::shared_ptr<Sampler>& sampler,
    std::vector<std::shared_ptr<AttachmentTexture>> textures) {
  if (set_ && textures == textures_) {
    return;
  }
  textures_ = std::move(textures);
  set_ = std::make_shared<DescriptorSet>();
  set_->SetLayout(layout);
  for (uint32_t i = 0; i < textures_.size(); i++) {
    set_->AddCombinedImageSampler(i, textures_[i]->image_views_[0], sampler);
  }
  set_->Bake();
}

ReflectionFeature::ReflectionFeature(std::shared_ptr<Renderer> renderer)
    : renderer_(std::move(renderer)),
      push_constants_(std::make_shared<ReflectionPushConstants>()) {
  trace_pipeline_ = MakePipeline(
      "reflection_trace.frag", {}, {"GeometryOutput", "Present", "Global"},
      {kSceneColorFormat, VK_FORMAT_R16_SFLOAT});
  blur_pipelines_[0] = MakePipeline("reflection_blur.frag", {},
                                    {"GeometryOutput", "SSAOBlur", "Global"},
                                    {kSceneColorFormat});
  blur_pipelines_[1] = MakePipeline("reflection_blur.frag", {"BLUR_VERTICAL"},
                                    {"GeometryOutput", "SSAOBlur", "Global"},
                                    {kSceneColorFormat});
  apply_pipelines_[0] = MakePipeline(
      "reflection_apply.frag", {},
      {"GeometryOutput", "SSAOOutput", "Present", "Global"},
      {kSceneColorFormat});
  apply_pipelines_[1] = MakePipeline(
      "reflection_apply.frag", {"USE_IBL"},
      {"GeometryOutput", "SSAOOutput", "Present", "Global", "IBL"},
      {kSceneColorFormat});
}

std::shared_ptr<Pipeline> ReflectionFeature::MakePipeline(
    const std::string& shader, const std::vector<std::string>& defines,
    const std::vector<std::string>& layouts,
    const std::vector<VkFormat>& targets) {
  auto pipeline = std::make_shared<Pipeline>(PipelineProperties{
      SamplingMode::DISABLED, CullModeBack, false, false, false, false});
  for (VkFormat format : targets) {
    pipeline->AddColorAttachment(format);
  }
  for (const std::string& layout : layouts) {
    pipeline->AddInputLayout(renderer_->GetDescriptorLayout(layout));
  }
  pipeline->AddPushConstant(push_constants_, VK_SHADER_STAGE_FRAGMENT_BIT);
  pipeline->AddShader(renderer_->CreateShader(
      {ShaderTypeVertex, ShaderLangGLSL, "main", ShaderSourceSource,
       "engine://shaders/fullscreen_shader.vert"}));
  pipeline->AddShader(renderer_->CreateShader(
      {ShaderTypeFragment, ShaderLangGLSL, "main", ShaderSourceSource,
       "engine://shaders/" + shader, defines}));
  pipeline->Bake();
  return pipeline;
}

bool ReflectionFeature::IsEnabled(const RenderContext& ctx) const {
  const RendererOptions& options = ctx.renderer.options();
  // The debug views replace what would be mirrored.
  return options.reflections_enabled && options.debug_cascades == 0;
}

// TOCHECK: run on a software driver only, also with MSAA, TAA and ray traced
// shadows. Check the time it takes on a GPU and that nothing flickers while
// the camera moves.
void ReflectionFeature::AddPasses(RenderGraph& graph,
                                  RenderResourceRegistry& registry,
                                  RenderContext& ctx) {
  PROFILE_ZONE_SCOPED_N("ReflectionFeature::AddPasses");
  auto* pool = &ctx.resources;
  auto renderer = renderer_;
  const glm::vec2 full = ctx.viewport_size;
  const glm::vec2 half = glm::max(glm::floor(full * 0.5f), glm::vec2(1.0f));
  auto declare = [&graph](const char* name, glm::vec2 size, VkFormat format) {
    return graph.DeclareTransient(
        RGTextureDesc{.name = name,
                      .width = static_cast<uint32_t>(size.x),
                      .height = static_cast<uint32_t>(size.y),
                      .format = format,
                      .samples = SamplingMode::DISABLED,
                      .type = AttachmentTextureType::Offscreen,
                      .layer_count = 1,
                      .sampled = true});
  };
  const RGResource traced = declare("reflection.traced", half,
                                    kSceneColorFormat);
  const RGResource way = declare("reflection.way", half, VK_FORMAT_R16_SFLOAT);
  const RGResource blurred[2] = {
      declare("reflection.blur_h", half, kSceneColorFormat),
      declare("reflection.blur_v", half, kSceneColorFormat)};
  const RGResource output = declare("reflection.color", full,
                                    kSceneColorFormat);
  const RGResource lit = registry.Get("LightingOut");

  auto reads_geometry = [&graph, &registry](uint32_t pass) {
    for (const char* name : {"GeoViewPos", "GeoWorldPos", "GeoDepth",
                             "GeoNormal", "GeoAlbedo", "GeoMaterial"}) {
      graph.PassReadsTexture(pass, registry.Get(name));
    }
  };

  uint32_t trace = graph.AddPass(
      "Reflection Trace", [this, renderer, pool](VkCommandBuffer) {
        const RendererOptions& options = renderer->options();
        push_constants_->reach = options.reflection_distance;
        push_constants_->max_roughness = options.reflection_max_roughness;
        push_constants_->strength = options.reflection_strength;
        trace_pipeline_->Bind();
        renderer->DrawFullscreen(trace_pipeline_,
                                 {pool->GetDescriptor("geometry.output"),
                                  pool->GetDescriptor("lighting.output"),
                                  pool->GetDescriptor("GlobalDescriptor")});
      });
  reads_geometry(trace);
  graph.PassReadsTexture(trace, lit);
  graph.PassWritesColor(trace, traced);
  graph.PassWritesColor(trace, way);
  graph.SetPassViewport(trace, half);
  graph.SetPassClearColor(trace, {0, 0, 0, 0});

  for (int i = 0; i < 2; i++) {
    const RGResource input = i == 0 ? traced : blurred[0];
    uint32_t blur = graph.AddPass(
        i == 0 ? "Reflection Blur H" : "Reflection Blur V",
        [this, renderer, pool, i](VkCommandBuffer) {
          blur_pipelines_[i]->Bind();
          renderer->DrawFullscreen(blur_pipelines_[i],
                                   {pool->GetDescriptor("geometry.output"),
                                    blur_inputs_[i].set(),
                                    pool->GetDescriptor("GlobalDescriptor")});
        });
    reads_geometry(blur);
    graph.PassReadsTexture(blur, input);
    graph.PassReadsTexture(blur, way);
    graph.PassWritesColor(blur, blurred[i]);
    graph.SetPassViewport(blur, half);
    graph.SetPassClearColor(blur, {0, 0, 0, 0});
    graph.SetPassResolveFn(
        blur, [this, renderer, i, input, way](RenderGraph& g) {
          blur_inputs_[i].Update(renderer->GetDescriptorLayout("SSAOBlur"),
                                 renderer->GetDefaultLinearSampler(),
                                 {g.GetTexture(input), g.GetTexture(way)});
        });
  }

  const bool use_ibl =
      pool->HasDescriptor("ibl.descriptor") && renderer->options().ibl_enabled;
  uint32_t apply = graph.AddPass(
      "Reflection Apply", [this, renderer, pool, use_ibl](VkCommandBuffer) {
        const auto& pipeline = apply_pipelines_[use_ibl];
        auto geometry = pool->GetDescriptor("geometry.output");
        auto ssao = pool->GetDescriptor("ssao.blur_v.output");
        auto global = pool->GetDescriptor("GlobalDescriptor");
        pipeline->Bind();
        if (use_ibl) {
          renderer->DrawFullscreen(
              pipeline, {geometry, ssao, apply_input_.set(), global,
                         pool->GetDescriptor("ibl.descriptor")});
        } else {
          renderer->DrawFullscreen(
              pipeline, {geometry, ssao, apply_input_.set(), global});
        }
      });
  reads_geometry(apply);
  graph.PassReadsTexture(apply, blurred[1]);
  if (registry.Has("SSAOBlurV")) {
    graph.PassReadsTexture(apply, registry.Get("SSAOBlurV"));
  }
  graph.PassWritesColor(apply, output);
  graph.SetPassViewport(apply, full);
  graph.SetPassClearColor(apply, {0, 0, 0, 0});
  graph.SetPassResolveFn(
      apply, [this, renderer, pool, blurred, output](RenderGraph& g) {
        auto layout = renderer->GetDescriptorLayout("Present");
        auto sampler = renderer->GetDefaultLinearSampler();
        apply_input_.Update(layout, sampler, {g.GetTexture(blurred[1])});
        output_.Update(layout, sampler, {g.GetTexture(output)});
        pool->SetDescriptor("reflection.output", output_.set());
      });
  registry.Register("ReflectionOut", output);
}

}  // namespace wiesel
