//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "rendering/w_compute_pipeline.h"

#include "rendering/w_renderer.h"

namespace wiesel {

// TOCHECK: written without a GPU at hand. Its one user, skinning for ray
// traced shadows, has since produced correct looking shadows; the validation
// output has not been read.

ComputePipeline::ComputePipeline(std::shared_ptr<Renderer> renderer)
    : renderer_(std::move(renderer)) {}

ComputePipeline::~ComputePipeline() {
  VkDevice device = renderer_->GetLogicalDevice();
  if (pipeline_ != VK_NULL_HANDLE) {
    vkDestroyPipeline(device, pipeline_, nullptr);
  }
  if (layout_ != VK_NULL_HANDLE) {
    vkDestroyPipelineLayout(device, layout_, nullptr);
  }
}

void ComputePipeline::SetShader(std::shared_ptr<Shader> shader) {
  shader_ = std::move(shader);
}

void ComputePipeline::AddInputLayout(
    std::shared_ptr<DescriptorSetLayout> layout) {
  descriptor_layouts_.push_back(std::move(layout));
}

void ComputePipeline::SetPushConstantSize(uint32_t size) {
  push_constant_size_ = size;
}

void ComputePipeline::Bake() {
  VkDevice device = renderer_->GetLogicalDevice();

  std::vector<VkDescriptorSetLayout> layouts;
  layouts.reserve(descriptor_layouts_.size());
  for (const auto& layout : descriptor_layouts_) {
    layouts.push_back(layout->layout_);
  }

  VkPushConstantRange push_range{};
  push_range.stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
  push_range.offset = 0;
  push_range.size = push_constant_size_;

  VkPipelineLayoutCreateInfo layout_info{};
  layout_info.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
  layout_info.setLayoutCount = static_cast<uint32_t>(layouts.size());
  layout_info.pSetLayouts = layouts.data();
  if (push_constant_size_ > 0) {
    layout_info.pushConstantRangeCount = 1;
    layout_info.pPushConstantRanges = &push_range;
  }
  WIESEL_CHECK_VKRESULT(
      vkCreatePipelineLayout(device, &layout_info, nullptr, &layout_));

  VkComputePipelineCreateInfo pipeline_info{};
  pipeline_info.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
  pipeline_info.stage.sType =
      VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
  pipeline_info.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
  pipeline_info.stage.module = shader_->shader_module_;
  pipeline_info.stage.pName = shader_->properties_.main.c_str();
  pipeline_info.layout = layout_;
  WIESEL_CHECK_VKRESULT(vkCreateComputePipelines(
      device, renderer_->pipeline_cache(), 1, &pipeline_info, nullptr,
      &pipeline_));
}

void ComputePipeline::Bind(VkCommandBuffer cmd) {
  vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipeline_);
}

void ComputePipeline::BindDescriptorSet(VkCommandBuffer cmd,
                                        VkDescriptorSet set, uint32_t index) {
  vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, layout_, index,
                          1, &set, 0, nullptr);
}

}  // namespace wiesel
