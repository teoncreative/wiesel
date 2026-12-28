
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

#include "rendering/w_render_feature.h"

namespace wiesel {

class AttachmentTexture;
class DescriptorSet;
class DescriptorSetLayout;
class Sampler;

// Matches reflection_params.glsl.
struct ReflectionPushConstants {
  float reach;
  float max_roughness;
  float strength;
};

// Smooth surfaces mirror what is on the screen. The rays are followed in half
// resolution (reflection_trace.frag), blurred by how rough the surface is and
// how far away the mirrored thing (reflection_blur.frag), and turned into the
// layer "ReflectionOut", which CompositeFeature adds to the lit scene. What is
// not on the screen stays the sky's reflection from the lighting pass.
class ReflectionFeature : public RenderFeature {
 public:
  explicit ReflectionFeature(std::shared_ptr<Renderer> renderer);

  const std::string& GetName() const override { return name_; }

  void SetupResources(RenderContext& /*ctx*/) override {}
  void AddPasses(RenderGraph& graph, RenderResourceRegistry& registry,
                 RenderContext& ctx) override;
  bool IsEnabled(const RenderContext& ctx) const override;

 private:
  // A set that reads textures of the graph, made again when it hands out
  // others.
  class Inputs {
   public:
    void Update(const std::shared_ptr<DescriptorSetLayout>& layout,
                const std::shared_ptr<Sampler>& sampler,
                std::vector<std::shared_ptr<AttachmentTexture>> textures);
    const std::shared_ptr<DescriptorSet>& set() const { return set_; }

   private:
    std::shared_ptr<DescriptorSet> set_;
    std::vector<std::shared_ptr<AttachmentTexture>> textures_;
  };

  std::shared_ptr<Pipeline> MakePipeline(
      const std::string& shader, const std::vector<std::string>& defines,
      const std::vector<std::string>& layouts,
      const std::vector<VkFormat>& targets);

  static inline std::string name_ = "Reflection";
  std::shared_ptr<Renderer> renderer_;
  std::shared_ptr<ReflectionPushConstants> push_constants_;
  std::shared_ptr<Pipeline> trace_pipeline_;
  std::shared_ptr<Pipeline> blur_pipelines_[2];
  // Without and with image based lighting.
  std::shared_ptr<Pipeline> apply_pipelines_[2];
  Inputs blur_inputs_[2];
  Inputs apply_input_;
  Inputs output_;
};

}  // namespace wiesel
