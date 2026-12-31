
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "rendering/w_render_feature.h"
#include "rendering/w_pipeline.h"
#include "rendering/w_renderer.h"
#include "w_engine.h"

namespace wiesel {

// TOCHECK: not run on a GPU. Every pass that draws at the frame's sample
// count sets up its pool targets here; a frame without MSAA should look as
// it did. Under MSAA the G-buffer's and the grid's multisampled images were
// created as sampled before, which nothing made use of: check the lit
// scene, the grid and picking in the editor viewport there.
void SetupColorTarget(CameraResourcePool& pool, Renderer& renderer,
                      const std::string& name, glm::vec2 size, VkFormat format,
                      SamplingMode samples) {
  uint32_t width = static_cast<uint32_t>(size.x);
  uint32_t height = static_cast<uint32_t>(size.y);
  bool multisampled = samples > SamplingMode::DISABLED;

  // A multisampled image is only ever resolved, never sampled.
  auto color = renderer.CreateAttachmentTexture(
      {width, height, AttachmentTextureType::Offscreen, 1, format, samples,
       !multisampled});
  auto resolve = color;
  if (multisampled) {
    resolve = renderer.CreateAttachmentTexture(
        {width, height, AttachmentTextureType::Resolve, 1, format,
         SamplingMode::DISABLED, true});
  }
  pool.SetTexture(name, color);
  pool.SetTexture(name + "_resolve", resolve);
}

void SetupColorLayer(CameraResourcePool& pool, Renderer& renderer,
                     const std::string& name, glm::vec2 size,
                     SamplingMode samples) {
  SetupColorTarget(pool, renderer, name + ".color", size,
                   kSceneColorFormat, samples);

  auto output = std::make_shared<DescriptorSet>();
  output->SetLayout(renderer.GetDescriptorLayout("Present"));
  output->AddCombinedImageSampler(
      0, pool.GetTexture(name + ".color_resolve")->image_views_[0],
      renderer.GetDefaultLinearSampler());
  output->Bake();
  pool.SetDescriptor(name + ".output", output);
}

void CameraResourcePool::SetTexture(const std::string& name,
                                    std::shared_ptr<AttachmentTexture> tex) {
  textures_[name] = std::move(tex);
}

std::shared_ptr<AttachmentTexture> CameraResourcePool::GetTexture(
    const std::string& name) const {
  auto it = textures_.find(name);
  if (it != textures_.end()) {
    return it->second;
  }
  LOG_ERROR(
      "CameraResourcePool: texture '{}' not found - a render feature "
      "may be disabled or not yet initialized",
      name);
  return nullptr;
}

bool CameraResourcePool::HasTexture(const std::string& name) const {
  return textures_.count(name) > 0;
}

void CameraResourcePool::SetDescriptor(const std::string& name,
                                       std::shared_ptr<DescriptorSet> ds) {
  auto it = descriptors_.find(name);
  if (it != descriptors_.end() && it->second) {
    std::shared_ptr<DescriptorSet> old = std::move(it->second);
    Engine::renderer()->GetDeletionQueue().Push([old]() {});
  }
  descriptors_[name] = std::move(ds);
}

std::shared_ptr<DescriptorSet> CameraResourcePool::GetDescriptor(
    const std::string& name) const {
  auto it = descriptors_.find(name);
  if (it != descriptors_.end()) {
    return it->second;
  }
  LOG_ERROR(
      "CameraResourcePool: descriptor '{}' not found - a render feature "
      "may be disabled or not yet initialized",
      name);
  return nullptr;
}

bool CameraResourcePool::HasDescriptor(const std::string& name) const {
  return descriptors_.count(name) > 0;
}

void CameraResourcePool::SetImageView(const std::string& name,
                                      std::shared_ptr<ImageView> view) {
  image_views_[name] = std::move(view);
}

std::shared_ptr<ImageView> CameraResourcePool::GetImageView(
    const std::string& name) const {
  auto it = image_views_.find(name);
  if (it != image_views_.end()) {
    return it->second;
  }
  return nullptr;
}

bool CameraResourcePool::HasImageView(const std::string& name) const {
  return image_views_.count(name) > 0;
}

void CameraResourcePool::SetBuffer(const std::string& name,
                                   std::shared_ptr<UniformBuffer> buf) {
  buffers_[name] = std::move(buf);
}

std::shared_ptr<UniformBuffer> CameraResourcePool::GetBuffer(
    const std::string& name) const {
  auto it = buffers_.find(name);
  if (it != buffers_.end()) {
    return it->second;
  }
  return nullptr;
}

bool CameraResourcePool::HasBuffer(const std::string& name) const {
  return buffers_.count(name) > 0;
}

void CameraResourcePool::Clear() {
  textures_.clear();
  for (auto& [key, ds] : descriptors_) {
    if (ds) {
      std::shared_ptr<DescriptorSet> old = std::move(ds);
      Engine::renderer()->GetDeletionQueue().Push([old]() {});
    }
  }
  descriptors_.clear();
  image_views_.clear();
  buffers_.clear();
  states_.clear();
}

void RenderResourceRegistry::Register(const std::string& name,
                                      RGResource handle) {
  resources_[name] = handle;
}

RGResource RenderResourceRegistry::Get(const std::string& name) const {
  auto it = resources_.find(name);
  if (it != resources_.end()) {
    return it->second;
  }
  return RGResource{};  // invalid handle
}

bool RenderResourceRegistry::Has(const std::string& name) const {
  return resources_.count(name) > 0;
}

RenderPipeline::RenderPipeline(std::shared_ptr<Renderer> renderer)
    : renderer_(std::move(renderer)) {}

void RenderPipeline::RemoveFeature(const std::string& name) {
  features_.erase(
      std::remove_if(features_.begin(), features_.end(),
                     [&name](const std::shared_ptr<RenderFeature>& f) {
                       return f->GetName() == name;
                     }),
      features_.end());
}

void RenderPipeline::SetupResources(RenderContext& ctx) {
  PROFILE_ZONE_SCOPED_N("RenderPipeline::SetupResources");
  for (auto& feature : features_) {
    if (feature->IsEnabled(ctx)) {
      feature->SetupResources(ctx);
    }
  }
}

void RenderPipeline::BuildRenderGraph(RenderGraph& graph, RenderContext& ctx) {
  PROFILE_ZONE_SCOPED_N("RenderPipeline::BuildRenderGraph");
  RenderResourceRegistry registry;
  for (auto& feature : features_) {
    if (feature->IsEnabled(ctx)) {
      feature->AddPasses(graph, registry, ctx);
    }
  }
}

std::shared_ptr<DescriptorSet> RenderPipeline::GetFinalOutputDescriptor(
    CameraResourcePool& pool) const {
  return pool.GetDescriptor("PipelineOutputDescriptor");
}

std::shared_ptr<AttachmentTexture> RenderPipeline::GetFinalOutputImage(
    CameraResourcePool& pool) const {
  return pool.GetTexture("PipelineOutput");
}

void GraphInputs::Update(const std::shared_ptr<DescriptorSetLayout>& layout,
                         std::vector<Input> inputs,
                         const std::shared_ptr<UniformBuffer>& buffer) {
  if (set_ && inputs == inputs_) {
    return;
  }
  inputs_ = std::move(inputs);
  set_ = std::make_shared<DescriptorSet>();
  set_->SetLayout(layout);
  for (uint32_t i = 0; i < inputs_.size(); i++) {
    const Input& input = inputs_[i];
    if (input.texture) {
      set_->AddCombinedImageSampler(i, input.texture->image_views_[0],
                                    input.sampler);
    }
  }
  if (buffer) {
    set_->AddUniformBuffer(static_cast<uint32_t>(inputs_.size()), buffer);
  }
  set_->Bake();
}

void GraphInputs::Update(
    const std::shared_ptr<DescriptorSetLayout>& layout,
    const std::shared_ptr<Sampler>& sampler,
    std::vector<std::shared_ptr<AttachmentTexture>> textures) {
  std::vector<Input> inputs;
  inputs.reserve(textures.size());
  for (std::shared_ptr<AttachmentTexture>& texture : textures) {
    inputs.push_back({std::move(texture), sampler});
  }
  Update(layout, std::move(inputs));
}

void SetPipelineOutput(CameraResourcePool& pool, Renderer& renderer,
                       GraphInputs& output,
                       std::shared_ptr<AttachmentTexture> picture) {
  output.Update(renderer.GetDescriptorLayout("Present"),
                renderer.GetDefaultLinearSampler(), {picture});
  pool.SetTexture("PipelineOutput", std::move(picture));
  pool.SetDescriptor("PipelineOutputDescriptor", output.set());
}

std::shared_ptr<Pipeline> MakeFullscreenPipeline(
    Renderer& renderer, const std::string& shader,
    const std::vector<std::string>& defines,
    const std::vector<std::shared_ptr<DescriptorSetLayout>>& sets,
    const std::vector<VkFormat>& targets,
    const std::function<void(Pipeline&)>& setup) {
  auto pipeline = std::make_shared<Pipeline>(PipelineProperties{
      SamplingMode::DISABLED, CullModeBack, false, false, false, false});
  for (VkFormat format : targets) {
    pipeline->AddColorAttachment(format);
  }
  for (const std::shared_ptr<DescriptorSetLayout>& set : sets) {
    pipeline->AddInputLayout(set);
  }
  if (setup) {
    setup(*pipeline);
  }
  pipeline->AddShader(renderer.CreateShader(
      {ShaderTypeVertex, ShaderLangGLSL, "main", ShaderSourceSource,
       "engine://shaders/fullscreen_shader.vert"}));
  pipeline->AddShader(renderer.CreateShader(
      {ShaderTypeFragment, ShaderLangGLSL, "main", ShaderSourceSource,
       "engine://shaders/" + shader, defines}));
  pipeline->Bake();
  return pipeline;
}

}  // namespace wiesel
