
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "rendering/features/w_ibl_feature.h"

#include "rendering/w_pipeline.h"
#include "rendering/w_renderer.h"
#include "util/w_logger.h"
#include "w_engine.h"

namespace wiesel {

IBLFeature::IBLFeature(std::shared_ptr<Renderer> renderer)
    : renderer_(std::move(renderer)) {}

IBLFeature::~IBLFeature() {
  Cleanup();
}

void IBLFeature::Cleanup() {
  brdf_lut_ = nullptr;
  ibl_descriptor_ = nullptr;
  skybox_ = nullptr;
}

bool IBLFeature::IsEnabled(const RenderContext& ctx) const {
  return ctx.renderer.options().ibl_enabled;
}

namespace {

// Helper: fill a VkRenderingAttachmentInfo for a single color target.
VkRenderingAttachmentInfo MakeColorInfo(VkImageView view) {
  VkRenderingAttachmentInfo info{};
  info.sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO;
  info.imageView = view;
  info.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
  info.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
  info.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  info.clearValue.color = {{0.0f, 0.0f, 0.0f, 1.0f}};
  return info;
}

void BeginRendering(VkCommandBuffer cmd, VkImageView view, uint32_t w,
                    uint32_t h) {
  VkRenderingAttachmentInfo color_info = MakeColorInfo(view);

  VkRenderingInfo ri{};
  ri.sType = VK_STRUCTURE_TYPE_RENDERING_INFO;
  ri.renderArea.offset = {0, 0};
  ri.renderArea.extent = {w, h};
  ri.layerCount = 1;
  ri.colorAttachmentCount = 1;
  ri.pColorAttachments = &color_info;

  vkCmdBeginRendering(cmd, &ri);
}

}  // namespace

void IBLFeature::GenerateBRDFLUT() {
  if (brdf_generated_) {
    return;
  }

  LOG_INFO("Generating BRDF LUT...");

  // Create output texture
  brdf_lut_ = renderer_->CreateAttachmentTexture(
      {kBRDFLUTSize, kBRDFLUTSize, AttachmentTextureType::Offscreen, 1,
       VK_FORMAT_R16G16_SFLOAT, SamplingMode::DISABLED, true});

  // Create pipeline
  auto vert = renderer_->CreateShader(
      {ShaderTypeVertex, ShaderLangGLSL, "main", ShaderSourceSource,
       "engine://shaders/fullscreen_shader.vert"});
  auto frag = renderer_->CreateShader({ShaderTypeFragment, ShaderLangGLSL,
                                       "main", ShaderSourceSource,
                                       "engine://shaders/brdf_lut.frag"});

  auto pipeline = std::make_shared<Pipeline>(PipelineProperties{});
  pipeline->AddColorAttachment(VK_FORMAT_R16G16_SFLOAT);
  pipeline->AddShader(vert);
  pipeline->AddShader(frag);
  pipeline->Bake();

  // Render
  VkCommandBuffer cmd = renderer_->BeginSingleTimeCommands();

  renderer_->TransitionImageLayout(
      cmd, brdf_lut_->images_[0], VK_FORMAT_R16G16_SFLOAT,
      VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, 1, 0,
      1);

  BeginRendering(cmd, brdf_lut_->image_views_[0]->handle_, kBRDFLUTSize,
                 kBRDFLUTSize);
  renderer_->SetViewport(glm::vec2{kBRDFLUTSize, kBRDFLUTSize}, cmd);
  pipeline->Bind(cmd);
  vkCmdDraw(cmd, 3, 1, 0, 0);
  vkCmdEndRendering(cmd);

  // Transition to shader read
  renderer_->TransitionImageLayout(
      cmd, brdf_lut_->images_[0], VK_FORMAT_R16G16_SFLOAT,
      VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
      VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 1, 0, 1);

  renderer_->EndSingleTimeCommands(cmd);

  brdf_generated_ = true;
  LOG_INFO("BRDF LUT generated ({}x{})", kBRDFLUTSize, kBRDFLUTSize);
}

void IBLFeature::SetupResources(RenderContext& ctx) {
  if (!IsEnabled(ctx)) {
    return;
  }

  GenerateBRDFLUT();

  skybox_ = ctx.scenes.primary().GetSkybox();
  if (!skybox_) {
    return;
  }

  // Register IBL descriptor layout if needed
  if (!renderer_->GetDescriptorLayout("IBL")) {
    auto layout = std::make_shared<DescriptorSetLayout>();
    layout->AddBinding(VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                       VK_SHADER_STAGE_FRAGMENT_BIT);  // irradiance
    layout->AddBinding(VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                       VK_SHADER_STAGE_FRAGMENT_BIT);  // prefilter
    layout->AddBinding(VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                       VK_SHADER_STAGE_FRAGMENT_BIT);  // brdfLUT
    layout->Bake();
    renderer_->RegisterDescriptorLayout("IBL", layout);
  }

  // Create the IBL descriptor set
  ibl_descriptor_ = std::make_shared<DescriptorSet>();
  ibl_descriptor_->SetLayout(renderer_->GetDescriptorLayout("IBL"));
  ibl_descriptor_->AddCombinedImageSampler(
      0, skybox_->diffuse_light_->image_view_,
      renderer_->GetDefaultLinearSampler());
  ibl_descriptor_->AddCombinedImageSampler(
      1, skybox_->mirrored_light_->image_view_,
      renderer_->GetDefaultLinearSampler());
  ibl_descriptor_->AddCombinedImageSampler(
      2, brdf_lut_->image_views_[0], renderer_->GetDefaultLinearSampler());
  ibl_descriptor_->Bake();

  ctx.resources.SetDescriptor("ibl.descriptor", ibl_descriptor_);
}

void IBLFeature::AddPasses(RenderGraph& graph, RenderResourceRegistry& registry,
                           RenderContext& ctx) {
  // The maps come with the sky, no per-frame render passes needed.
  // The descriptor is available via "ibl.descriptor" in the resource pool.
}

}  // namespace wiesel
