
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "rendering/features/w_motion_blur_feature.h"
#include "rendering/w_pipeline.h"
#include "rendering/w_renderer.h"
#include "scene/w_scene.h"

namespace wiesel {

namespace {

// What it keeps per camera.
struct MotionBlurState {
  GraphInputs input;
  GraphInputs output;
};

}  // namespace

MotionBlurFeature::MotionBlurFeature(std::shared_ptr<Renderer> renderer)
    : renderer_(std::move(renderer)) {
  // Pipeline (2-input layout + global layout + push constants)
  push_constants_ = std::make_shared<MotionBlurPushConstants>();
  auto fullscreen_vert = renderer_->CreateShader(
      {ShaderTypeVertex, ShaderLangGLSL, "main", ShaderSourceSource,
       "engine://shaders/fullscreen_shader.vert"});
  auto frag = renderer_->CreateShader({ShaderTypeFragment, ShaderLangGLSL,
                                       "main", ShaderSourceSource,
                                       "engine://shaders/motion_blur.frag"});
  pipeline_ = std::make_shared<Pipeline>(PipelineProperties{
      SamplingMode::DISABLED, CullModeBack, false, false, false, false});
  pipeline_->AddColorAttachment(kSceneColorFormat);
  pipeline_->AddInputLayout(
      renderer_->GetDescriptorLayout("Postprocess2Input"));
  pipeline_->AddInputLayout(renderer_->GetDescriptorLayout("Global"));
  pipeline_->AddPushConstant(push_constants_, VK_SHADER_STAGE_FRAGMENT_BIT);
  pipeline_->AddShader(fullscreen_vert);
  pipeline_->AddShader(frag);
  pipeline_->Bake();
}

bool MotionBlurFeature::IsEnabled(const RenderContext& ctx) const {
  return ctx.renderer.options().motion_blur_enabled;
}

void MotionBlurFeature::SetupResources(RenderContext& /*ctx*/) {}

void MotionBlurFeature::AddPasses(RenderGraph& graph,
                                  RenderResourceRegistry& registry,
                                  RenderContext& ctx) {
  PROFILE_ZONE_SCOPED_N("MotionBlurFeature::AddPasses");
  auto* pool = &ctx.resources;
  auto renderer = renderer_;
  auto push_constants = push_constants_;
  uint32_t rw = static_cast<uint32_t>(ctx.viewport_size.x);
  uint32_t rh = static_cast<uint32_t>(ctx.viewport_size.y);

  RGResource motion_blur_out = graph.DeclareTransient(RGTextureDesc{
      .name = "motion_blur.color",
      .width = rw,
      .height = rh,
      .format = kSceneColorFormat,
      .samples = SamplingMode::DISABLED,
      .type = AttachmentTextureType::Offscreen,
      .layer_count = 1,
      .sampled = true});

  RGResource pipeline_input = registry.Get("PipelineOutput");
  RGResource geo_world_pos = registry.Get("GeoWorldPos");

  auto& state = ctx.resources.State<MotionBlurState>();
  auto pipeline = pipeline_;
  uint32_t motion_blur = graph.AddPass(
      "MotionBlur",
      [&state, pool, renderer, pipeline, push_constants](VkCommandBuffer) {
        auto& s = renderer->options();
        push_constants->strength = s.motion_blur_strength;
        push_constants->num_samples = s.motion_blur_samples;
        pipeline->Bind();
        renderer->DrawFullscreen(
            pipeline,
            {state.input.set(), pool->GetDescriptor("GlobalDescriptor")});
      });
  graph.PassReadsTexture(motion_blur, pipeline_input);
  graph.PassReadsTexture(motion_blur, geo_world_pos);
  graph.PassWritesColor(motion_blur, motion_blur_out);
  graph.SetPassViewport(motion_blur, ctx.viewport_size);
  graph.SetPassClearColor(motion_blur, {0, 0, 0, 0});
  graph.SetPassResolveFn(
      motion_blur,
      [&state, renderer, pool, motion_blur_out, pipeline_input,
       geo_world_pos](RenderGraph& g) {
        state.input.Update(
            renderer->GetDescriptorLayout("Postprocess2Input"),
            {{g.GetTexture(pipeline_input),
              renderer->GetDefaultLinearSampler()},
             {g.GetTexture(geo_world_pos),
              renderer->GetDefaultNearestSampler()}});
        SetPipelineOutput(*pool, *renderer, state.output,
                          g.GetTexture(motion_blur_out));
      });

  registry.Register("PipelineOutput", motion_blur_out);
}

}  // namespace wiesel
