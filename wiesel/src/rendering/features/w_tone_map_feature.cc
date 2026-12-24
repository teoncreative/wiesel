
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "rendering/features/w_tone_map_feature.h"
#include "rendering/w_pipeline.h"
#include "rendering/w_renderer.h"
#include "scene/w_scene.h"

namespace wiesel {

ToneMapFeature::ToneMapFeature(std::shared_ptr<Renderer> renderer)
    : renderer_(std::move(renderer)) {
  push_constants_ = std::make_shared<ToneMapPushConstants>();
  auto fullscreen_vert = renderer_->CreateShader(
      {ShaderTypeVertex, ShaderLangGLSL, "main", ShaderSourceSource,
       "engine://shaders/fullscreen_shader.vert"});
  auto frag = renderer_->CreateShader({ShaderTypeFragment, ShaderLangGLSL,
                                       "main", ShaderSourceSource,
                                       "engine://shaders/tone_map.frag"});
  pipeline_ = std::make_shared<Pipeline>(PipelineProperties{
      SamplingMode::DISABLED, CullModeBack, false, false, false, false});
  pipeline_->AddColorAttachment(renderer_->GetSwapChainImageFormat());
  pipeline_->AddInputLayout(renderer_->GetDescriptorLayout("Present"));
  pipeline_->AddPushConstant(push_constants_, VK_SHADER_STAGE_FRAGMENT_BIT);
  pipeline_->AddShader(fullscreen_vert);
  pipeline_->AddShader(frag);
  pipeline_->Bake();
}

void ToneMapFeature::AddPasses(RenderGraph& graph,
                            RenderResourceRegistry& registry,
                            RenderContext& ctx) {
  PROFILE_ZONE_SCOPED_N("ToneMapFeature::AddPasses");
  auto* pool = &ctx.resources;
  auto renderer = renderer_;
  auto push_constants = push_constants_;
  glm::vec2 viewport_size = ctx.viewport_size;
  uint32_t rw = static_cast<uint32_t>(viewport_size.x);
  uint32_t rh = static_cast<uint32_t>(viewport_size.y);

  RGResource tone_map_out = graph.DeclareTransient(RGTextureDesc{
      .name = "tone_map.color",
      .width = rw,
      .height = rh,
      .format = renderer->GetSwapChainImageFormat(),
      .samples = SamplingMode::DISABLED,
      .type = AttachmentTextureType::Offscreen,
      .layer_count = 1,
      .sampled = true});

  RGResource pipeline_input = registry.Get("PipelineOutput");

  auto pipeline = pipeline_;
  uint32_t tone_map = graph.AddPass(
      "ToneMap",
      [this, renderer, pipeline, push_constants](VkCommandBuffer) {
        const RendererOptions& options = renderer->options();
        push_constants->exposure = options.exposure;
        push_constants->raw = options.only_ssao || options.debug_cascades > 1;
        pipeline->Bind();
        renderer->DrawFullscreen(pipeline, {input_desc_});
      });
  graph.PassReadsTexture(tone_map, pipeline_input);
  graph.PassWritesColor(tone_map, tone_map_out);
  graph.SetPassViewport(tone_map, viewport_size);
  graph.SetPassClearColor(tone_map, {0, 0, 0, 0});
  graph.SetPassResolveFn(
      tone_map,
      [this, renderer, pool, tone_map_out, pipeline_input](RenderGraph& g) {
        auto output = g.GetTexture(tone_map_out);
        auto input = g.GetTexture(pipeline_input);
        auto present_layout = renderer->GetDescriptorLayout("Present");
        auto linear = renderer->GetDefaultLinearSampler();

        if (output_key_ != output.get()) {
          auto desc = std::make_shared<DescriptorSet>();
          desc->SetLayout(present_layout);
          desc->AddCombinedImageSampler(0, output->image_views_[0], linear);
          desc->Bake();
          output_desc_ = desc;
          output_key_ = output.get();
        }

        if (input_key_ != input.get()) {
          auto desc = std::make_shared<DescriptorSet>();
          desc->SetLayout(present_layout);
          desc->AddCombinedImageSampler(0, input->image_views_[0], linear);
          desc->Bake();
          input_desc_ = desc;
          input_key_ = input.get();
        }

        pool->SetTexture("PipelineOutput", output);
        pool->SetDescriptor("PipelineOutputDescriptor", output_desc_);
      });

  registry.Register("PipelineOutput", tone_map_out);
}

}  // namespace wiesel
