//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "rendering/features/w_bloom_feature.h"

#include "rendering/w_pipeline.h"
#include "rendering/w_renderer.h"
#include "scene/w_scene.h"
#include "w_engine.h"

namespace wiesel {

namespace {

// What it keeps per camera.
struct BloomState {
  GraphInputs extract;
  // The selective extract reads the scene and the glow of opaque meshes in
  // one set, then a set each for what is laid over them, back to front:
  // transparent meshes ("TransparencyGlow") and effects ("ParticleGlow").
  GraphInputs selective_scene;
  std::array<GraphInputs, 2> selective_layers;
  GraphInputs blur_h;
  GraphInputs blur_v;
  GraphInputs blur_h2;
  GraphInputs blur_v2;
  // The picture so far and the final blur.
  GraphInputs composite;
  GraphInputs output;
};

}  // namespace

BloomFeature::BloomFeature(std::shared_ptr<Renderer> renderer)
    : renderer_(std::move(renderer)) {
  extract_push_ = std::make_shared<BloomExtractPushConstants>();
  selective_push_ = std::make_shared<BloomSelectivePushConstants>();
  blur_push_ = std::make_shared<BloomBlurPushConstants>();
  composite_push_ = std::make_shared<BloomCompositePushConstants>();

  auto fullscreen_vert = renderer_->CreateShader(
      {ShaderTypeVertex, ShaderLangGLSL, "main", ShaderSourceSource,
       "engine://shaders/fullscreen_shader.vert"});
  auto present_layout = renderer_->GetDescriptorLayout("Present");

  // Extract pipeline
  auto extract_frag = renderer_->CreateShader(
      {ShaderTypeFragment, ShaderLangGLSL, "main", ShaderSourceSource,
       "engine://shaders/bloom_extract.frag"});
  {
    PipelineProperties props{};
    props.enable_depth_test = false;
    props.enable_depth_write = false;
    extract_pipeline_ = std::make_shared<Pipeline>(props);
  }
  extract_pipeline_->AddColorAttachment(kSceneColorFormat);
  extract_pipeline_->AddInputLayout(present_layout);
  extract_pipeline_->AddPushConstant(extract_push_,
                                     VK_SHADER_STAGE_FRAGMENT_BIT);
  extract_pipeline_->AddShader(fullscreen_vert);
  extract_pipeline_->AddShader(extract_frag);
  extract_pipeline_->Bake();

  // Selective extract: scene and mesh glow in set 0, then a set per layer.
  auto selective_frag = renderer_->CreateShader(
      {ShaderTypeFragment, ShaderLangGLSL, "main", ShaderSourceSource,
       "engine://shaders/bloom_extract_selective.frag"});
  {
    PipelineProperties props{};
    props.enable_depth_test = false;
    props.enable_depth_write = false;
    selective_extract_pipeline_ = std::make_shared<Pipeline>(props);
  }
  selective_extract_pipeline_->AddColorAttachment(
      kSceneColorFormat);
  selective_extract_pipeline_->AddInputLayout(
      renderer_->GetDescriptorLayout("Postprocess2Input"));
  selective_extract_pipeline_->AddInputLayout(present_layout);
  selective_extract_pipeline_->AddInputLayout(present_layout);
  selective_extract_pipeline_->AddPushConstant(selective_push_,
                                               VK_SHADER_STAGE_FRAGMENT_BIT);
  selective_extract_pipeline_->AddShader(fullscreen_vert);
  selective_extract_pipeline_->AddShader(selective_frag);
  selective_extract_pipeline_->Bake();

  // Blur pipelines using shared gaussian_blur.frag
  auto blur_h_frag = renderer_->CreateShader(
      {ShaderTypeFragment, ShaderLangGLSL, "main", ShaderSourceSource,
                               "engine://shaders/gaussian_blur.frag",
                               {"USE_PUSH_RADIUS"}});
  auto blur_v_frag =
      renderer_->CreateShader({ShaderTypeFragment,
                               ShaderLangGLSL,
                               "main",
                               ShaderSourceSource,
                               "engine://shaders/gaussian_blur.frag",
                               {"USE_PUSH_RADIUS", "BLUR_VERTICAL"}});

  auto create_blur_pipeline = [&](const std::shared_ptr<Shader>& frag) {
    PipelineProperties props{};
    props.enable_depth_test = false;
    props.enable_depth_write = false;
    auto pipeline = std::make_shared<Pipeline>(props);
    pipeline->AddColorAttachment(kSceneColorFormat);
    pipeline->AddInputLayout(present_layout);
    pipeline->AddPushConstant(blur_push_, VK_SHADER_STAGE_FRAGMENT_BIT);
    pipeline->AddShader(fullscreen_vert);
    pipeline->AddShader(frag);
    pipeline->Bake();
    return pipeline;
  };

  blur_h_pipeline_ = create_blur_pipeline(blur_h_frag);
  blur_v_pipeline_ = create_blur_pipeline(blur_v_frag);
  blur_h2_pipeline_ = create_blur_pipeline(blur_h_frag);
  blur_v2_pipeline_ = create_blur_pipeline(blur_v_frag);

  // Composite pipeline
  auto composite_frag = renderer_->CreateShader(
      {ShaderTypeFragment, ShaderLangGLSL, "main", ShaderSourceSource,
       "engine://shaders/bloom_composite.frag"});
  {
    PipelineProperties props{};
    props.enable_depth_test = false;
    props.enable_depth_write = false;
    composite_pipeline_ = std::make_shared<Pipeline>(props);
  }
  composite_pipeline_->AddColorAttachment(kSceneColorFormat);
  composite_pipeline_->AddInputLayout(
      renderer_->GetDescriptorLayout("Postprocess2Input"));
  composite_pipeline_->AddPushConstant(composite_push_,
                                       VK_SHADER_STAGE_FRAGMENT_BIT);
  composite_pipeline_->AddShader(fullscreen_vert);
  composite_pipeline_->AddShader(composite_frag);
  composite_pipeline_->Bake();
}

// TOCHECK: not run on a GPU. Turn bloom off and on while running, also with
// every other post feature off: the picture should stay, without its halos.
bool BloomFeature::IsEnabled(const RenderContext& ctx) const {
  return ctx.renderer.options().bloom_enabled;
}

void BloomFeature::SetupResources(RenderContext& /*ctx*/) {}

void BloomFeature::AddPasses(RenderGraph& graph,
                             RenderResourceRegistry& registry,
                             RenderContext& ctx) {
  PROFILE_ZONE_SCOPED_N("BloomFeature::AddPasses");
  auto* pool = &ctx.resources;
  auto& state = ctx.resources.State<BloomState>();
  auto renderer = renderer_;
  auto& opts = renderer_->options();
  bool hq = opts.bloom_high_quality;

  extract_push_->threshold = opts.bloom_threshold;
  extract_push_->clamp_value = opts.bloom_clamp;

  float base_radius = 8.0f;
  blur_push_->radius = base_radius * static_cast<float>(opts.bloom_scatter);

  glm::vec3 tint = SrgbToLinear(opts.bloom_tint);
  composite_push_->tint_intensity =
      glm::vec4(tint, static_cast<float>(opts.bloom_intensity));

  uint32_t rw = static_cast<uint32_t>(ctx.viewport_size.x);
  uint32_t rh = static_cast<uint32_t>(ctx.viewport_size.y);
  glm::vec2 half_vp = {rw / 2, rh / 2};

  RGTextureDesc half_desc{
      .name = {},
      .width = rw / 2,
      .height = rh / 2,
      .format = kSceneColorFormat,
      .samples = SamplingMode::DISABLED,
      .type = AttachmentTextureType::Offscreen,
      .layer_count = 1,
      .sampled = true};

  half_desc.name = "bloom.extract";
  RGResource extract_out = graph.DeclareTransient(half_desc);
  half_desc.name = "bloom.blur_h";
  RGResource blur_h_out = graph.DeclareTransient(half_desc);
  half_desc.name = "bloom.blur_v";
  RGResource blur_v_out = graph.DeclareTransient(half_desc);
  RGResource composite_out = graph.DeclareTransient(RGTextureDesc{
      .name = "bloom.composite",
      .width = rw,
      .height = rh,
      .format = kSceneColorFormat,
      .samples = SamplingMode::DISABLED,
      .type = AttachmentTextureType::Offscreen,
      .layer_count = 1,
      .sampled = true});

  RGResource pipeline_input = registry.Get("PipelineOutput");

  // Wire a single-sampler stage (extract or blur iteration): pass reads
  // input_resource, writes output_resource.
  auto emit_stage = [&, renderer](
                        const std::shared_ptr<Pipeline>& pipeline,
                        GraphInputs& input, RGResource input_resource,
                        RGResource output_resource, const char* pass_name) {
    uint32_t pass = graph.AddPass(
        pass_name,
        [renderer, pipeline, &input](VkCommandBuffer) {
          pipeline->Bind();
          renderer->DrawFullscreen(pipeline, {input.set()});
        });
    graph.PassReadsTexture(pass, input_resource);
    graph.PassWritesColor(pass, output_resource);
    graph.SetPassViewport(pass, half_vp);
    graph.SetPassClearColor(pass, {0, 0, 0, 0});
    graph.SetPassResolveFn(
        pass,
        [renderer, &input, input_resource](RenderGraph& g) {
          input.Update(renderer->GetDescriptorLayout("Present"),
                       renderer->GetDefaultLinearSampler(),
                       {g.GetTexture(input_resource)});
        });
  };

  // TOCHECK: the selective mode has not been drawn, for meshes or effects.
  // It is off by default and leaves the plain extract below untouched. Also
  // check a frame with no transparent mesh and one with no effects, where a
  // layer's set is bound to the scene and its flag is off.
  bool selective = opts.SelectiveBloom() && registry.Has("GeoNormal");
  if (selective) {
    RGResource mesh_glow = registry.Get("GeoNormal");
    // What was laid over the opaque scene and asked to glow, back to front.
    // Each pass writes its layer in this mode, when it draws at all.
    // Something has to be bound to a layer's set either way.
    const char* const layer_names[] = {"TransparencyGlow", "ParticleGlow"};
    std::array<RGResource, 2> layers;
    std::array<bool, 2> has_layer;
    for (size_t i = 0; i < layers.size(); i++) {
      has_layer[i] = registry.Has(layer_names[i]);
      layers[i] = has_layer[i] ? registry.Get(layer_names[i]) : pipeline_input;
    }
    // Which layers there are differs per camera, so the constants are set
    // when this camera's pass draws.
    BloomSelectivePushConstants constants{};
    constants.clamp_value = opts.bloom_clamp;
    constants.has_transparent = has_layer[0] ? 1.0f : 0.0f;
    constants.has_effects = has_layer[1] ? 1.0f : 0.0f;

    auto pipeline = selective_extract_pipeline_;
    uint32_t pass =
        graph.AddPass("Bloom Extract Selective",
                      [this, &state, renderer, pipeline,
                       constants](VkCommandBuffer) {
                        *selective_push_ = constants;
                        pipeline->Bind();
                        renderer->DrawFullscreen(
                            pipeline, {state.selective_scene.set(),
                                       state.selective_layers[0].set(),
                                       state.selective_layers[1].set()});
                      });
    graph.PassReadsTexture(pass, pipeline_input);
    graph.PassReadsTexture(pass, mesh_glow);
    for (size_t i = 0; i < layers.size(); i++) {
      if (has_layer[i]) {
        graph.PassReadsTexture(pass, layers[i]);
      }
    }
    graph.PassWritesColor(pass, extract_out);
    graph.SetPassViewport(pass, half_vp);
    graph.SetPassClearColor(pass, {0, 0, 0, 0});
    graph.SetPassResolveFn(pass, [&state, renderer, pipeline_input, mesh_glow,
                                  layers](RenderGraph& g) {
      auto linear = renderer->GetDefaultLinearSampler();
      state.selective_scene.Update(
          renderer->GetDescriptorLayout("Postprocess2Input"), linear,
          {g.GetTexture(pipeline_input), g.GetTexture(mesh_glow)});
      for (size_t i = 0; i < layers.size(); i++) {
        state.selective_layers[i].Update(
            renderer->GetDescriptorLayout("Present"), linear,
            {g.GetTexture(layers[i])});
      }
    });
  } else {
    emit_stage(extract_pipeline_, state.extract, pipeline_input,
               extract_out, "Bloom Extract");
  }
  emit_stage(blur_h_pipeline_, state.blur_h, extract_out, blur_h_out,
             "Bloom Blur H");
  emit_stage(blur_v_pipeline_, state.blur_v, blur_h_out, blur_v_out,
             "Bloom Blur V");

  RGResource final_blur = blur_v_out;
  if (hq) {
    half_desc.name = "bloom.blur_h2";
    RGResource blur_h2_out = graph.DeclareTransient(half_desc);
    half_desc.name = "bloom.blur_v2";
    RGResource blur_v2_out = graph.DeclareTransient(half_desc);

    emit_stage(blur_h2_pipeline_, state.blur_h2, blur_v_out, blur_h2_out,
               "Bloom Blur H2");
    emit_stage(blur_v2_pipeline_, state.blur_v2, blur_h2_out, blur_v2_out,
               "Bloom Blur V2");

    final_blur = blur_v2_out;
  }

  // Composite: reads (PipelineOutput, final_blur), writes bloom.composite,
  // publishes itself as the new PipelineOutput for downstream features.
  auto composite_pipeline = composite_pipeline_;
  uint32_t comp_pass = graph.AddPass(
      "Bloom Composite",
      [&state, renderer, composite_pipeline](VkCommandBuffer) {
        composite_pipeline->Bind();
        renderer->DrawFullscreen(composite_pipeline, {state.composite.set()});
      });
  graph.PassReadsTexture(comp_pass, pipeline_input);
  graph.PassReadsTexture(comp_pass, final_blur);
  graph.PassWritesColor(comp_pass, composite_out);
  graph.SetPassViewport(comp_pass, ctx.viewport_size);
  graph.SetPassClearColor(comp_pass, {0, 0, 0, 0});
  graph.SetPassResolveFn(
      comp_pass,
      [&state, renderer, pool, composite_out, pipeline_input,
       final_blur](RenderGraph& g) {
        state.composite.Update(
            renderer->GetDescriptorLayout("Postprocess2Input"),
            renderer->GetDefaultLinearSampler(),
            {g.GetTexture(pipeline_input), g.GetTexture(final_blur)});
        SetPipelineOutput(*pool, *renderer, state.output,
                          g.GetTexture(composite_out));
      });

  registry.Register("PipelineOutput", composite_out);
}

}  // namespace wiesel
