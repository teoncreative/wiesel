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

#include "util/w_utils.h"
#include "w_descriptorlayout.h"
#include "w_pch.h"
#include "w_shader.h"

namespace wiesel {

class Renderer;

// One compute shader with its descriptor set layouts, in set order, and an
// optional push constant block.
class ComputePipeline {
 public:
  explicit ComputePipeline(std::shared_ptr<Renderer> renderer);
  ~ComputePipeline();

  void SetShader(std::shared_ptr<Shader> shader);
  void AddInputLayout(std::shared_ptr<DescriptorSetLayout> layout);
  void SetPushConstantSize(uint32_t size);
  void Bake();

  void Bind(VkCommandBuffer cmd);
  void BindDescriptorSet(VkCommandBuffer cmd, VkDescriptorSet set,
                         uint32_t index = 0);

  template <typename T>
  void PushConstants(VkCommandBuffer cmd, const T& data) {
    vkCmdPushConstants(cmd, layout_, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(T),
                       &data);
  }

 private:
  std::shared_ptr<Renderer> renderer_;
  std::shared_ptr<Shader> shader_;
  std::vector<std::shared_ptr<DescriptorSetLayout>> descriptor_layouts_;
  uint32_t push_constant_size_ = 0;

  VkPipeline pipeline_ = VK_NULL_HANDLE;
  VkPipelineLayout layout_ = VK_NULL_HANDLE;
};

}  // namespace wiesel
