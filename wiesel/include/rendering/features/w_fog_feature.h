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
#include "scene/w_fog.h"

namespace wiesel {

// Fog in the air (scene/w_fog.h): the layer of the scene and the volumes in
// it, lit by the sun with its shadows and by the point lights. A ray per pixel
// is followed through the fog alone, at a part of the size (fog_march.frag),
// smoothed (fog_blur.frag) and brought back to size along the edges of the
// scene (fog_apply.frag). CompositeFeature lays "FogOut" over the lit scene.
// Transparent meshes, particles and sprites come after it and stay clear.
class FogFeature : public RenderFeature {
 public:
  explicit FogFeature(std::shared_ptr<Renderer> renderer);

  const std::string& GetName() const override { return name_; }

  void SetupResources(RenderContext& /*ctx*/) override {}
  void AddPasses(RenderGraph& graph, RenderResourceRegistry& registry,
                 RenderContext& ctx) override;
  bool IsEnabled(const RenderContext& ctx) const override;

 private:
  // Puts the fog into the buffer the shaders read, when the GPU gets there.
  void WriteFog(const FogUniformData& data) const;

  static inline std::string name_ = "Fog";
  std::shared_ptr<Renderer> renderer_;
  std::shared_ptr<DescriptorSetLayout> layout_;
  std::shared_ptr<UniformBuffer> buffer_;
  std::shared_ptr<DescriptorSet> fog_set_;
  // Without and with image based lighting.
  std::shared_ptr<Pipeline> march_pipelines_[2];
  std::shared_ptr<Pipeline> blur_pipelines_[2];
  std::shared_ptr<Pipeline> apply_pipeline_;
  GraphInputs blur_inputs_[2];
  GraphInputs apply_input_;
  GraphInputs output_;
  glm::vec3 drift_ = glm::vec3(0.0f);
  float last_time_ = 0.0f;
};

}  // namespace wiesel
