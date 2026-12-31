
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "rendering/features/w_toon_feature.h"
#include "rendering/w_pipeline.h"
#include "rendering/w_renderer.h"
#include "scene/w_scene.h"

namespace wiesel {

namespace {

// What it keeps per camera.
struct ToonState {
  // The picture so far, normals and depth.
  GraphInputs input;
  GraphInputs output;
};

}  // namespace

ToonFeature::ToonFeature(std::shared_ptr<Renderer> renderer)
    : renderer_(std::move(renderer)) {
  // 3-sampler descriptor layout (scene color + normals + depth)
  toon_input_layout_ = std::make_shared<DescriptorSetLayout>();
  toon_input_layout_->AddBinding(VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                                 VK_SHADER_STAGE_FRAGMENT_BIT);
  toon_input_layout_->AddBinding(VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                                 VK_SHADER_STAGE_FRAGMENT_BIT);
  toon_input_layout_->AddBinding(VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                                 VK_SHADER_STAGE_FRAGMENT_BIT);
  toon_input_layout_->Bake();

  // Pipeline
  push_constants_ = std::make_shared<ToonPushConstants>();
  auto fullscreen_vert = renderer_->CreateShader(
      {ShaderTypeVertex, ShaderLangGLSL, "main", ShaderSourceSource,
       "engine://shaders/fullscreen_shader.vert"});
  auto frag = renderer_->CreateShader({ShaderTypeFragment, ShaderLangGLSL,
                                       "main", ShaderSourceSource,
                                       "engine://shaders/toon_shader.frag"});
  pipeline_ = std::make_shared<Pipeline>(PipelineProperties{
      SamplingMode::DISABLED, CullModeBack, false, false, false, false});
  pipeline_->AddColorAttachment(kSceneColorFormat);
  pipeline_->AddInputLayout(toon_input_layout_);
  pipeline_->AddPushConstant(push_constants_, VK_SHADER_STAGE_FRAGMENT_BIT);
  pipeline_->AddShader(fullscreen_vert);
  pipeline_->AddShader(frag);
  pipeline_->Bake();
}

// TOCHECK: was never part of the default pipeline before, and has not run on
// a GPU since it joined it.

bool ToonFeature::IsEnabled(const RenderContext& ctx) const {
  return ctx.renderer.options().toon_enabled;
}

void ToonFeature::SetupResources(RenderContext& /*ctx*/) {}

void ToonFeature::AddPasses(RenderGraph& graph,
                            RenderResourceRegistry& registry,
                            RenderContext& ctx) {
  PROFILE_ZONE_SCOPED_N("ToonFeature::AddPasses");
  auto* pool = &ctx.resources;
  auto renderer = renderer_;
  auto push_constants = push_constants_;
  uint32_t rw = static_cast<uint32_t>(ctx.viewport_size.x);
  uint32_t rh = static_cast<uint32_t>(ctx.viewport_size.y);

  RGResource toon_out = graph.DeclareTransient(RGTextureDesc{
      .name = "toon.color",
      .width = rw,
      .height = rh,
      .format = kSceneColorFormat,
      .samples = SamplingMode::DISABLED,
      .type = AttachmentTextureType::Offscreen,
      .layer_count = 1,
      .sampled = true});

  RGResource pipeline_input = registry.Get("PipelineOutput");
  RGResource geo_normal = registry.Get("GeoNormal");
  RGResource geo_depth = registry.Get("GeoDepth");

  auto pipeline = pipeline_;
  auto input_layout = toon_input_layout_;
  auto& state = ctx.resources.State<ToonState>();
  uint32_t toon_pass = graph.AddPass(
      "Toon", [&state, renderer, pipeline, push_constants](VkCommandBuffer) {
        const RendererOptions& options = renderer->options();
        push_constants->bands = options.toon_bands;
        push_constants->edge_threshold = options.toon_edge_threshold;
        push_constants->edge_strength = options.toon_edge_strength;
        pipeline->Bind();
        renderer->DrawFullscreen(pipeline, {state.input.set()});
      });
  graph.PassReadsTexture(toon_pass, pipeline_input);
  graph.PassReadsTexture(toon_pass, geo_normal);
  graph.PassReadsTexture(toon_pass, geo_depth);
  graph.PassWritesColor(toon_pass, toon_out);
  graph.SetPassViewport(toon_pass, ctx.viewport_size);
  graph.SetPassClearColor(toon_pass, {0, 0, 0, 0});
  graph.SetPassResolveFn(
      toon_pass,
      [&state, renderer, pool, toon_out, pipeline_input, geo_normal, geo_depth,
       input_layout](RenderGraph& g) {
        auto nearest = renderer->GetDefaultNearestSampler();
        state.input.Update(input_layout,
                           {{g.GetTexture(pipeline_input),
                             renderer->GetDefaultLinearSampler()},
                            {g.GetTexture(geo_normal), nearest},
                            {g.GetTexture(geo_depth), nearest}});
        SetPipelineOutput(*pool, *renderer, state.output,
                          g.GetTexture(toon_out));
      });

  registry.Register("PipelineOutput", toon_out);
}

}  // namespace wiesel
