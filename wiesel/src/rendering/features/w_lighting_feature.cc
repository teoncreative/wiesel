
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "rendering/features/w_lighting_feature.h"
#include "rendering/w_pipeline.h"
#include "rendering/w_renderer.h"
#include "scene/w_scene.h"

namespace wiesel {

LightingFeature::LightingFeature(std::shared_ptr<Renderer> renderer)
    : renderer_(std::move(renderer)) {
  auto skybox_vert = renderer_->CreateShader(
      {ShaderTypeVertex, ShaderLangGLSL, "main", ShaderSourceSource,
       "engine://shaders/skybox_shader.vert"});
  auto skybox_frag = renderer_->CreateShader(
      {ShaderTypeFragment, ShaderLangGLSL, "main", ShaderSourceSource,
       "engine://shaders/skybox_shader.frag"});
  skybox_pipeline_ = std::make_shared<Pipeline>(
      PipelineProperties{renderer_->options().msaa_mode, CullModeFront, false,
                         false, true, false});
  skybox_pipeline_->AddColorAttachment(kSceneColorFormat);
  skybox_pipeline_->AddInputLayout(renderer_->GetDescriptorLayout("Skybox"));
  skybox_pipeline_->AddInputLayout(renderer_->GetDescriptorLayout("Global"));
  skybox_pipeline_->AddShader(skybox_vert);
  skybox_pipeline_->AddShader(skybox_frag);
  skybox_pipeline_->Bake();

  no_ssao_ = renderer_->CreateBlankTexture("No SSAO");

  // Lighting pipeline
  auto fullscreen_vert = renderer_->CreateShader(
      {ShaderTypeVertex, ShaderLangGLSL, "main", ShaderSourceSource,
       "engine://shaders/fullscreen_shader.vert"});
  auto lighting_frag = renderer_->CreateShader(
      {ShaderTypeFragment, ShaderLangGLSL, "main", ShaderSourceSource,
       "engine://shaders/lighting_shader.frag"});
  lighting_pipeline_ = std::make_shared<Pipeline>(PipelineProperties{
      renderer_->options().msaa_mode, CullModeBack, false, true, true, false});
  lighting_pipeline_->AddColorAttachment(kSceneColorFormat);
  lighting_pipeline_->AddInputLayout(
      renderer_->GetDescriptorLayout("GeometryOutput"));
  lighting_pipeline_->AddInputLayout(
      renderer_->GetDescriptorLayout("SSAOOutput"));
  lighting_pipeline_->AddInputLayout(renderer_->GetDescriptorLayout("Global"));
  lighting_pipeline_->AddInputLayout(renderer_->GetDescriptorLayout("Skybox"));
  lighting_pipeline_->AddShader(fullscreen_vert);
  lighting_pipeline_->AddShader(lighting_frag);
  lighting_pipeline_->Bake();

  // IBL variant: same as base but with USE_IBL define and IBL descriptor
  {
    auto ibl_lighting_frag =
        renderer_->CreateShader({ShaderTypeFragment,
                                 ShaderLangGLSL,
                                 "main",
                                 ShaderSourceSource,
                                 "engine://shaders/lighting_shader.frag",
                                 {"USE_IBL"}});

    ibl_lighting_pipeline_ = std::make_shared<Pipeline>(
        PipelineProperties{renderer_->options().msaa_mode, CullModeBack, false,
                           true, true, false});
    ibl_lighting_pipeline_->AddColorAttachment(kSceneColorFormat);
    ibl_lighting_pipeline_->AddInputLayout(
        renderer_->GetDescriptorLayout("GeometryOutput"));
    ibl_lighting_pipeline_->AddInputLayout(
        renderer_->GetDescriptorLayout("SSAOOutput"));
    ibl_lighting_pipeline_->AddInputLayout(
        renderer_->GetDescriptorLayout("Global"));
    ibl_lighting_pipeline_->AddInputLayout(
        renderer_->GetDescriptorLayout("IBL"));
    ibl_lighting_pipeline_->AddShader(fullscreen_vert);
    ibl_lighting_pipeline_->AddShader(ibl_lighting_frag);
    ibl_lighting_pipeline_->Bake();
  }

  // RT shadow variant: same pipeline but with USE_RT_SHADOWS define and extra descriptor set
  if (renderer_->IsRayTracingSupported()) {
    auto rt_lighting_frag =
        renderer_->CreateShader({ShaderTypeFragment,
                                 ShaderLangGLSL,
                                 "main",
                                 ShaderSourceSource,
                                 "engine://shaders/lighting_shader.frag",
                                 {"USE_RT_SHADOWS"}});

    rt_shadow_desc_layout_ = std::make_shared<DescriptorSetLayout>();
    rt_shadow_desc_layout_->AddBinding(VK_DESCRIPTOR_TYPE_STORAGE_IMAGE,
                                       VK_SHADER_STAGE_FRAGMENT_BIT);
    rt_shadow_desc_layout_->Bake();

    rt_lighting_pipeline_ = std::make_shared<Pipeline>(
        PipelineProperties{renderer_->options().msaa_mode, CullModeBack, false,
                           true, true, false});
    rt_lighting_pipeline_->AddColorAttachment(kSceneColorFormat);
    rt_lighting_pipeline_->AddInputLayout(
        renderer_->GetDescriptorLayout("GeometryOutput"));
    rt_lighting_pipeline_->AddInputLayout(
        renderer_->GetDescriptorLayout("SSAOOutput"));
    rt_lighting_pipeline_->AddInputLayout(
        renderer_->GetDescriptorLayout("Global"));
    rt_lighting_pipeline_->AddInputLayout(rt_shadow_desc_layout_);
    rt_lighting_pipeline_->AddShader(fullscreen_vert);
    rt_lighting_pipeline_->AddShader(rt_lighting_frag);
    rt_lighting_pipeline_->Bake();

    // RT + IBL variant
    auto rt_ibl_lighting_frag =
        renderer_->CreateShader({ShaderTypeFragment,
                                 ShaderLangGLSL,
                                 "main",
                                 ShaderSourceSource,
                                 "engine://shaders/lighting_shader.frag",
                                 {"USE_RT_SHADOWS", "USE_IBL"}});

    rt_ibl_lighting_pipeline_ = std::make_shared<Pipeline>(
        PipelineProperties{renderer_->options().msaa_mode, CullModeBack, false,
                           true, true, false});
    rt_ibl_lighting_pipeline_->AddColorAttachment(kSceneColorFormat);
    rt_ibl_lighting_pipeline_->AddInputLayout(
        renderer_->GetDescriptorLayout("GeometryOutput"));
    rt_ibl_lighting_pipeline_->AddInputLayout(
        renderer_->GetDescriptorLayout("SSAOOutput"));
    rt_ibl_lighting_pipeline_->AddInputLayout(
        renderer_->GetDescriptorLayout("Global"));
    rt_ibl_lighting_pipeline_->AddInputLayout(rt_shadow_desc_layout_);
    rt_ibl_lighting_pipeline_->AddInputLayout(
        renderer_->GetDescriptorLayout("IBL"));
    rt_ibl_lighting_pipeline_->AddShader(fullscreen_vert);
    rt_ibl_lighting_pipeline_->AddShader(rt_ibl_lighting_frag);
    rt_ibl_lighting_pipeline_->Bake();
  }
}

void LightingFeature::SetupResources(RenderContext& ctx) {
  PROFILE_ZONE_SCOPED_N("LightingFeature::SetupResources");
  auto& pool = ctx.resources;
  auto& renderer = *renderer_;
  // The lit scene: "lighting.color" and "lighting.output", its resolved
  // image with a linear sampler.
  SetupColorLayer(pool, renderer, "lighting", ctx.viewport_size,
                  renderer.options().msaa_mode);

  // If SSAO is disabled, create a fallback descriptor with a 1x1 white texture
  // so the lighting shader has a valid binding (it checks cam.enableSSAO in
  // the shader and won't sample it, but Vulkan requires a valid descriptor).
  auto fallback_desc = std::make_shared<DescriptorSet>();
  fallback_desc->SetLayout(renderer.GetDescriptorLayout("SSAOBlur"));
  fallback_desc->AddCombinedImageSampler(0, no_ssao_->image_view_,
                                         renderer.GetDefaultNearestSampler());
  fallback_desc->AddCombinedImageSampler(1, no_ssao_->image_view_,
                                         renderer.GetDefaultNearestSampler());
  fallback_desc->Bake();
  pool.SetDescriptor("lighting.no_ssao", fallback_desc);

  // RT shadow descriptor for reading the shadow mask in the lighting shader
  if (rt_shadow_desc_layout_ && pool.HasTexture("rt_shadow.mask")) {
    auto rt_shadow_desc = std::make_shared<DescriptorSet>();
    rt_shadow_desc->SetLayout(rt_shadow_desc_layout_);
    rt_shadow_desc->AddStorageImage(
        0, pool.GetTexture("rt_shadow.mask")->image_views_[0]);
    rt_shadow_desc->Bake();
    pool.SetDescriptor("lighting.rt_shadow", rt_shadow_desc);
  }
}

void LightingFeature::AddPasses(RenderGraph& graph,
                                RenderResourceRegistry& registry,
                                RenderContext& ctx) {
  PROFILE_ZONE_SCOPED_N("LightingFeature::AddPasses");
  CameraResourcePool* pool = &ctx.resources;
  std::shared_ptr<Renderer> renderer = renderer_;
  MultiScene& scenes = ctx.scenes;

  // Import lighting output texture from pool
  RGColorTarget lighting_color =
      graph.ImportColor("LightingColor", pool->GetTexture("lighting.color"),
                        pool->GetTexture("lighting.color_resolve"));
  RGResource lighting_out = lighting_color.resolve;

  // Get references to geometry and SSAO outputs from the registry
  RGResource geo_view_pos = registry.Get("GeoViewPos");
  RGResource geo_world_pos = registry.Get("GeoWorldPos");
  RGResource geo_depth = registry.Get("GeoDepth");
  RGResource geo_normal = registry.Get("GeoNormal");
  RGResource geo_albedo = registry.Get("GeoAlbedo");
  RGResource geo_material = registry.Get("GeoMaterial");
  RGResource ssao_blur_v = registry.Get("SSAOBlurV");
  RGResource shadow_depth = registry.Get("ShadowDepth");

  // What SSAO left there reads images that are gone once it is turned off.
  // This pass is not the only one that looks there.
  if (!ssao_blur_v.IsValid()) {
    pool->SetDescriptor("ssao.blur_v.output",
                        pool->GetDescriptor("lighting.no_ssao"));
  }

  // Check if RT shadow mask is available and shadows are enabled
  bool use_rt_shadows = renderer_->options().shadows_enabled &&
                        renderer_->options().rt_shadows_enabled &&
                        registry.Has("RTShadowMask") && rt_lighting_pipeline_ &&
                        pool->HasDescriptor("lighting.rt_shadow");
  RGResource rt_shadow_mask;
  if (use_rt_shadows) {
    rt_shadow_mask = registry.Get("RTShadowMask");
  }

  // Select pipeline variant based on RT shadows and IBL availability
  bool use_ibl =
      pool->HasDescriptor("ibl.descriptor") && renderer_->options().ibl_enabled;

  std::shared_ptr<Pipeline> skybox_pipeline = skybox_pipeline_;
  std::shared_ptr<Pipeline> lighting_pipeline;
  if (use_rt_shadows && use_ibl && rt_ibl_lighting_pipeline_) {
    lighting_pipeline = rt_ibl_lighting_pipeline_;
  } else if (use_rt_shadows) {
    lighting_pipeline = rt_lighting_pipeline_;
  } else if (use_ibl && ibl_lighting_pipeline_) {
    lighting_pipeline = ibl_lighting_pipeline_;
  } else {
    lighting_pipeline = lighting_pipeline_;
  }

  bool is_ortho = ctx.camera.projection_mode == ProjectionMode::Orthographic;
  uint32_t lighting = graph.AddPass(
      "Lighting",
      [pool, renderer, &scenes, skybox_pipeline, lighting_pipeline,
       use_rt_shadows, use_ibl, is_ortho](VkCommandBuffer) {
        if (!is_ortho) {
          skybox_pipeline->Bind();
          auto skybox = scenes.primary().GetSkybox();
          if (skybox) {
            renderer->DrawSkybox(skybox);
          }
        }
        lighting_pipeline->Bind();
        if (use_rt_shadows && use_ibl) {
          renderer->DrawFullscreen(lighting_pipeline,
                                   {pool->GetDescriptor("geometry.output"),
                                    pool->GetDescriptor("ssao.blur_v.output"),
                                    pool->GetDescriptor("GlobalDescriptor"),
                                    pool->GetDescriptor("lighting.rt_shadow"),
                                    pool->GetDescriptor("ibl.descriptor")});
        } else if (use_rt_shadows) {
          renderer->DrawFullscreen(lighting_pipeline,
                                   {pool->GetDescriptor("geometry.output"),
                                    pool->GetDescriptor("ssao.blur_v.output"),
                                    pool->GetDescriptor("GlobalDescriptor"),
                                    pool->GetDescriptor("lighting.rt_shadow")});
        } else if (use_ibl) {
          renderer->DrawFullscreen(lighting_pipeline,
                                   {pool->GetDescriptor("geometry.output"),
                                    pool->GetDescriptor("ssao.blur_v.output"),
                                    pool->GetDescriptor("GlobalDescriptor"),
                                    pool->GetDescriptor("ibl.descriptor")});
        } else {
          renderer->DrawFullscreen(lighting_pipeline,
                                   {pool->GetDescriptor("geometry.output"),
                                    pool->GetDescriptor("ssao.blur_v.output"),
                                    pool->GetDescriptor("GlobalDescriptor")});
        }
      });

  graph.PassReadsTexture(lighting, geo_view_pos);
  graph.PassReadsTexture(lighting, geo_world_pos);
  graph.PassReadsTexture(lighting, geo_depth);
  graph.PassReadsTexture(lighting, geo_normal);
  graph.PassReadsTexture(lighting, geo_albedo);
  graph.PassReadsTexture(lighting, geo_material);
  if (ssao_blur_v.IsValid()) {
    graph.PassReadsTexture(lighting, ssao_blur_v);
  }
  if (shadow_depth.IsValid()) {
    graph.PassReadsTexture(lighting, shadow_depth);
  }
  if (rt_shadow_mask.IsValid()) {
    graph.PassReadsStorageImage(lighting, rt_shadow_mask);
  }
  graph.PassWritesColor(lighting, lighting_color);
  graph.SetPassViewport(lighting, ctx.viewport_size);
  if (is_ortho) {
    auto& bg = ctx.camera.background_color;
    graph.SetPassClearColor(lighting,
                            SrgbToLinear(Colorf{bg.r, bg.g, bg.b, bg.a}));
  } else {
    graph.SetPassClearColor(lighting,
                            SrgbToLinear(renderer->GetClearColor()));
  }

  // Register output for downstream features (e.g. Composite)
  registry.Register("LightingOut", lighting_out);
}

}  // namespace wiesel
