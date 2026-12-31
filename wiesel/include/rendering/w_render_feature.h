
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#pragma once

#include <entt/entt.hpp>
#include <typeindex>
#include "util/w_utils.h"
#include "w_descriptor.h"
#include "w_pch.h"
#include "w_rendergraph.h"
#include "w_texture.h"

namespace wiesel {

class Pipeline;
class Renderer;
class Scene;
class MultiScene;
struct CameraComponent;
class RenderPipeline;

// Dynamic resource storage. Replaces flat CameraComponent fields.
// Resources are stored by name and looked up at runtime.
class CameraResourcePool {
 public:
  void SetTexture(const std::string& name,
                  std::shared_ptr<AttachmentTexture> tex);
  std::shared_ptr<AttachmentTexture> GetTexture(const std::string& name) const;
  bool HasTexture(const std::string& name) const;

  void SetDescriptor(const std::string& name,
                     std::shared_ptr<DescriptorSet> ds);
  std::shared_ptr<DescriptorSet> GetDescriptor(const std::string& name) const;
  bool HasDescriptor(const std::string& name) const;

  void SetImageView(const std::string& name, std::shared_ptr<ImageView> view);
  std::shared_ptr<ImageView> GetImageView(const std::string& name) const;
  bool HasImageView(const std::string& name) const;

  void SetBuffer(const std::string& name, std::shared_ptr<UniformBuffer> buf);
  std::shared_ptr<UniformBuffer> GetBuffer(const std::string& name) const;
  bool HasBuffer(const std::string& name) const;

  // What a feature keeps for this camera between frames: a struct of the
  // feature, made on first use. Features are shared by all cameras, so nothing
  // that depends on the camera may live in the feature itself.
  template <typename T>
  T& State() {
    std::shared_ptr<void>& state = states_[typeid(T)];
    if (!state) {
      state = std::make_shared<T>();
    }
    return *static_cast<T*>(state.get());
  }

  // Before the targets are made anew, which the states may point to.
  void ClearStates() { states_.clear(); }

  void Clear();

 private:
  std::unordered_map<std::string, std::shared_ptr<AttachmentTexture>> textures_;
  std::unordered_map<std::string, std::shared_ptr<DescriptorSet>> descriptors_;
  std::unordered_map<std::string, std::shared_ptr<ImageView>> image_views_;
  std::unordered_map<std::string, std::shared_ptr<UniformBuffer>> buffers_;
  std::unordered_map<std::type_index, std::shared_ptr<void>> states_;
};

// Creates the color target "<name>" at `samples` and "<name>_resolve", what
// later passes sample of it: its single sampled resolve under MSAA,
// otherwise the same texture.
void SetupColorTarget(CameraResourcePool& pool, Renderer& renderer,
                      const std::string& name, glm::vec2 size, VkFormat format,
                      SamplingMode samples);

// Sets up the layer a pass draws for Composite to lay over the lit scene:
// the color target "<name>.color" in the swap chain's format and
// "<name>.output", its resolved image as Composite samples it.
void SetupColorLayer(CameraResourcePool& pool, Renderer& renderer,
                     const std::string& name, glm::vec2 size,
                     SamplingMode samples);

// A set that reads textures of the graph, made again when it hands out others.
// Belongs into the state of a camera, see CameraResourcePool::State.
class GraphInputs {
 public:
  // The binding of an input is its place in the list. One without a texture
  // stays unbound.
  struct Input {
    std::shared_ptr<AttachmentTexture> texture;
    std::shared_ptr<Sampler> sampler;

    bool operator==(const Input&) const = default;
  };

  // `buffer` is bound after the inputs.
  void Update(const std::shared_ptr<DescriptorSetLayout>& layout,
              std::vector<Input> inputs,
              const std::shared_ptr<UniformBuffer>& buffer = nullptr);
  void Update(const std::shared_ptr<DescriptorSetLayout>& layout,
              const std::shared_ptr<Sampler>& sampler,
              std::vector<std::shared_ptr<AttachmentTexture>> textures);

  const std::shared_ptr<DescriptorSet>& set() const { return set_; }

 private:
  std::shared_ptr<DescriptorSet> set_;
  std::vector<Input> inputs_;
};

// Hands `picture` on as the "PipelineOutput" of the camera. `output` is the
// set it is read through, for the feature to keep.
void SetPipelineOutput(CameraResourcePool& pool, Renderer& renderer,
                       GraphInputs& output,
                       std::shared_ptr<AttachmentTexture> picture);

// A pipeline that runs a fragment shader of the engine over the whole target.
// `setup` adds what else it needs before it is baked.
std::shared_ptr<Pipeline> MakeFullscreenPipeline(
    Renderer& renderer, const std::string& shader,
    const std::vector<std::string>& defines,
    const std::vector<std::shared_ptr<DescriptorSetLayout>>& sets,
    const std::vector<VkFormat>& targets,
    const std::function<void(Pipeline&)>& setup = nullptr);

// Context passed to features during resource setup and pass building.
struct RenderContext {
  Renderer& renderer;
  MultiScene& scenes;
  CameraComponent& camera;
  CameraResourcePool& resources;
  // The size of the scene and of what works on its pixels, up to FXAA. Passes
  // that test against the G-buffer's depth draw at this size too, even when
  // they come later.
  glm::vec2 viewport_size;
  // The size of the finished picture. The first pass that lays something over
  // the scene scales it to this.
  glm::vec2 output_size;
  bool is_external = false;
  bool show_grid = false;
  entt::entity camera_entity = entt::null;
  // Editor icons for cameras, lights and emitters. External views only.
  bool show_icons = true;
};

// Named render graph resource registry.
// Features register their outputs by well-known names so downstream features
// can look them up as inputs.
class RenderResourceRegistry {
 public:
  void Register(const std::string& name, RGResource handle);
  RGResource Get(const std::string& name) const;
  bool Has(const std::string& name) const;

 private:
  std::unordered_map<std::string, RGResource> resources_;
};

// Abstract base class for a render feature.
// Each feature encapsulates a reusable rendering effect (shadow mapping,
// SSAO, bloom, etc.) and owns its own GPU pipelines and render passes.
class RenderFeature {
 public:
  virtual ~RenderFeature() = default;
  virtual const std::string& GetName() const = 0;

  // Create GPU resources (textures, framebuffers, descriptors) and store
  // them in ctx.resources. Called when camera resources are dirty.
  virtual void SetupResources(RenderContext& ctx) = 0;

  // Add passes to the render graph. Import resources from the pool,
  // wire reads/writes, and register outputs in the registry.
  virtual void AddPasses(RenderGraph& graph, RenderResourceRegistry& registry,
                         RenderContext& ctx) = 0;

  // Whether this feature should run this frame.
  virtual bool IsEnabled(const RenderContext& ctx) const { return true; }
};

// Ordered list of features = a complete render pipeline.
// Applications create a RenderPipeline, add features to it, and assign
// it to the scene or to individual cameras.
class RenderPipeline {
 public:
  explicit RenderPipeline(std::shared_ptr<Renderer> renderer);

  template <typename T, typename... Args>
  T& AddFeature(Args&&... args) {
    auto feature = std::make_shared<T>(std::forward<Args>(args)...);
    T& ref = *feature;
    features_.push_back(std::move(feature));
    return ref;
  }

  void RemoveFeature(const std::string& name);

  // Setup all feature resources for a camera.
  void SetupResources(RenderContext& ctx);

  // Build the render graph for a camera (calls each feature's AddPasses).
  void BuildRenderGraph(RenderGraph& graph, RenderContext& ctx);

  // Well-known resource names:
  //   "PipelineOutput"           - final color attachment for the pipeline
  //   "PipelineOutputDescriptor" - descriptor set for PipelineOutput
  //   "GlobalDescriptor"         - per-frame global UBO descriptor
  //   "ShadowGlobalDescriptor"   - shadow pass global UBO descriptor
  //   "geometry.albedo_resolve"    - G-buffer albedo
  //   "geometry.normal_resolve"    - G-buffer normals
  //   "geometry.depth_stencil"     - G-buffer depth/stencil
  //   "geometry.entity_id_resolve" - G-buffer entity ID for picking
  //   "geometry.output"          - G-buffer output descriptor
  //   "lighting.output"          - lighting pass output descriptor
  //   "ssao.output"              - SSAO output descriptor
  //   "shadow.depth_stencil"     - shadow map depth
  //
  // Read a color target through its "_resolve" name: under MSAA the target
  // itself is multisampled and can only be drawn to.
  //
  // Naming convention: "{feature}.{resource}" (e.g. "bloom.composite").
  // Custom features should use a unique prefix to avoid collisions.

  // Get the final output from the "PipelineOutput" convention.
  std::shared_ptr<DescriptorSet> GetFinalOutputDescriptor(
      CameraResourcePool& pool) const;
  std::shared_ptr<AttachmentTexture> GetFinalOutputImage(
      CameraResourcePool& pool) const;

  const std::vector<std::shared_ptr<RenderFeature>>& GetFeatures() const {
    return features_;
  }

  std::shared_ptr<Renderer> GetRenderer() const { return renderer_; }

 private:
  std::shared_ptr<Renderer> renderer_;
  std::vector<std::shared_ptr<RenderFeature>> features_;
};

}  // namespace wiesel
