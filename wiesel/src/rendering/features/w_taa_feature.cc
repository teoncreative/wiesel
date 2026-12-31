
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "rendering/features/w_taa_feature.h"
#include "rendering/w_pipeline.h"
#include "rendering/w_renderer.h"
#include "scene/w_scene.h"

namespace wiesel {

namespace {

// What it keeps per camera.
struct TaaState {
  // The picture of the frame before.
  std::shared_ptr<AttachmentTexture> history;
  GraphInputs input;
  GraphInputs output;
  GraphInputs copy_input;
};

}  // namespace

TAAFeature::TAAFeature(std::shared_ptr<Renderer> renderer)
    : renderer_(std::move(renderer)) {
  auto fullscreen_vert = renderer_->CreateShader(
      {ShaderTypeVertex, ShaderLangGLSL, "main", ShaderSourceSource,
       "engine://shaders/fullscreen_shader.vert"});

  // TAA pipeline (3 inputs: current frame, history, depth)
  auto taa_frag = renderer_->CreateShader({ShaderTypeFragment, ShaderLangGLSL,
                                           "main", ShaderSourceSource,
                                           "engine://shaders/taa.frag"});
  taa_pipeline_ = std::make_shared<Pipeline>(PipelineProperties{
      SamplingMode::DISABLED, CullModeBack, false, false, false, false});
  taa_pipeline_->AddColorAttachment(kSceneColorFormat);
  taa_pipeline_->AddInputLayout(renderer_->GetDescriptorLayout("TAA"));
  taa_pipeline_->AddInputLayout(renderer_->GetDescriptorLayout("Global"));
  taa_pipeline_->AddShader(fullscreen_vert);
  taa_pipeline_->AddShader(taa_frag);
  taa_pipeline_->Bake();

  // Copy pipeline (passthrough for history copy)
  auto copy_frag = renderer_->CreateShader(
      {ShaderTypeFragment, ShaderLangGLSL, "main", ShaderSourceSource,
       "engine://shaders/quad_shader.frag"});
  copy_pipeline_ = std::make_shared<Pipeline>(PipelineProperties{
      SamplingMode::DISABLED, CullModeBack, false, false, false, false});
  copy_pipeline_->AddColorAttachment(kSceneColorFormat);
  copy_pipeline_->AddInputLayout(renderer_->GetDescriptorLayout("Present"));
  copy_pipeline_->AddShader(fullscreen_vert);
  copy_pipeline_->AddShader(copy_frag);
  copy_pipeline_->Bake();
}

bool TAAFeature::IsEnabled(const RenderContext& ctx) const {
  return ctx.renderer.options().aa_mode == AntiAliasingMode::TAA;
}

void TAAFeature::SetupResources(RenderContext& /*ctx*/) {}

void TAAFeature::AddPasses(RenderGraph& graph, RenderResourceRegistry& registry,
                           RenderContext& ctx) {
  PROFILE_ZONE_SCOPED_N("TAAFeature::AddPasses");
  auto* pool = &ctx.resources;
  auto renderer = renderer_;
  uint32_t rw = static_cast<uint32_t>(ctx.viewport_size.x);
  uint32_t rh = static_cast<uint32_t>(ctx.viewport_size.y);

  // Made anew with the state when the size changes.
  auto& state = ctx.resources.State<TaaState>();
  if (!state.history) {
    AttachmentTextureProps props{};
    props.width = rw;
    props.height = rh;
    props.type = AttachmentTextureType::Offscreen;
    props.image_count = 1;
    props.image_format = kSceneColorFormat;
    props.sampling_mode = SamplingMode::DISABLED;
    props.sampled = true;
    state.history = renderer->CreateAttachmentTexture(props);
  }

  RGResource taa_out = graph.DeclareTransient(RGTextureDesc{
      .name = "taa.output",
      .width = rw,
      .height = rh,
      .format = kSceneColorFormat,
      .samples = SamplingMode::DISABLED,
      .type = AttachmentTextureType::Offscreen,
      .layer_count = 1,
      .sampled = true});
  RGResource taa_history = graph.ImportTexture("TAAHistory", state.history);

  RGResource pipeline_input = registry.Get("PipelineOutput");
  RGResource geo_depth = registry.Get("GeoDepth");

  // --- TAA pass ---
  auto taa_pipeline = taa_pipeline_;
  uint32_t taa_pass = graph.AddPass(
      "TAA",
      [&state, pool, renderer, taa_pipeline](VkCommandBuffer) {
        taa_pipeline->Bind();
        renderer->DrawFullscreen(
            taa_pipeline,
            {state.input.set(), pool->GetDescriptor("GlobalDescriptor")});
      });
  graph.PassReadsTexture(taa_pass, pipeline_input);
  // History is from the previous frame - external read to barrier without
  // creating an edge (avoids cycle with TAA History Copy).
  graph.PassReadsExternalTexture(taa_pass, taa_history);
  graph.PassReadsTexture(taa_pass, geo_depth);
  graph.PassWritesColor(taa_pass, taa_out);
  graph.SetPassViewport(taa_pass, ctx.viewport_size);
  graph.SetPassClearColor(taa_pass, {0, 0, 0, 0});
  graph.SetPassResolveFn(
      taa_pass,
      [&state, renderer, pool, taa_out, taa_history, pipeline_input,
       geo_depth](RenderGraph& g) {
        auto linear = renderer->GetDefaultLinearSampler();
        state.input.Update(renderer->GetDescriptorLayout("TAA"),
                           {{g.GetTexture(pipeline_input), linear},
                            {g.GetTexture(taa_history), linear},
                            {g.GetTexture(geo_depth),
                             renderer->GetDefaultNearestSampler()}});
        SetPipelineOutput(*pool, *renderer, state.output,
                          g.GetTexture(taa_out));
      });

  // --- History copy pass ---
  auto copy_pipeline = copy_pipeline_;
  uint32_t taa_copy = graph.AddPass(
      "TAA History Copy",
      [&state, renderer, copy_pipeline](VkCommandBuffer) {
        copy_pipeline->Bind();
        renderer->DrawFullscreen(copy_pipeline, {state.copy_input.set()});
      });
  graph.PassReadsTexture(taa_copy, taa_out);
  graph.PassWritesColor(taa_copy, taa_history);
  graph.SetPassViewport(taa_copy, ctx.viewport_size);
  graph.SetPassClearColor(taa_copy, {0, 0, 0, 0});
  graph.SetPassResolveFn(
      taa_copy,
      [&state, renderer, taa_out](RenderGraph& g) {
        state.copy_input.Update(renderer->GetDescriptorLayout("Present"),
                                renderer->GetDefaultLinearSampler(),
                                {g.GetTexture(taa_out)});
      });

  registry.Register("PipelineOutput", taa_out);
}

}  // namespace wiesel
