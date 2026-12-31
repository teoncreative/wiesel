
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

class DescriptorSet;

enum CullMode { CullModeNone, CullModeBack, CullModeFront, CullModeBoth };

enum CompareOp {
  CompareOpLess,
  CompareOpLessOrEqual,
  CompareOpGreater,
  CompareOpGreaterOrEqual,
  CompareOpEqual,
  CompareOpAlways,
  CompareOpNever,
};

enum class PrimitiveTopology {
  TriangleList,
  LineList,
};

struct PipelineProperties {
  SamplingMode sampling_mode;
  CullMode cull_mode;
  bool enable_wireframe;  // needs VkPhysicalDeviceFeatures::fillModeNonSolid
  bool enable_alpha_blending;
  bool enable_depth_test = true;
  bool enable_depth_write = true;
  CompareOp depth_compare_op = CompareOpLess;
  PrimitiveTopology topology = PrimitiveTopology::TriangleList;
  float depth_bias_constant = 0.0f;
  float depth_bias_slope = 0.0f;

  // Stencil
  bool enable_stencil_test = false;
  VkStencilOp stencil_pass_op = VK_STENCIL_OP_KEEP;
  VkCompareOp stencil_compare_op = VK_COMPARE_OP_ALWAYS;

  // Color write mask (set false to disable color writes, e.g. for stencil-only pass)
  bool color_write_enabled = true;
};

struct PushConstant {
  VkShaderStageFlags flags;
  uint32_t size;
  uint32_t offset;
  std::shared_ptr<void> ptr;
};

class Pipeline {
 public:
  explicit Pipeline(PipelineProperties properties);
  ~Pipeline();

  void AddColorAttachment(VkFormat format);
  void SetColorAttachments(std::vector<VkFormat> formats);
  void SetDepthAttachment(VkFormat format);
  void AddInputLayout(std::shared_ptr<DescriptorSetLayout> layout);
  void AddDynamicState(VkDynamicState state);
  void AddShader(std::shared_ptr<Shader> shader);

  template <typename T>
  void AddShader(std::shared_ptr<Shader> shader, T* data,
                 std::vector<VkSpecializationMapEntry> mapEntries) {
    shaders_.push_back({.shader = shader,
                        .specialization = {.data = data,
                                           .data_size = sizeof(*data),
                                           .map_entries = mapEntries}});
  }

  void SetVertexData(
      VkVertexInputBindingDescription input_binding_description,
      std::vector<VkVertexInputAttributeDescription> attribute_descriptions);
  void SetVertexData(
      std::vector<VkVertexInputBindingDescription> input_binding_descriptions,
      std::vector<VkVertexInputAttributeDescription> attribute_descriptions);

  template <typename T>
  void AddPushConstant(std::shared_ptr<T> ptr, VkShaderStageFlags flags) {
    assert(ptr);
    push_constants_.push_back(
        PushConstant{.flags = flags,
                     .size = sizeof(T),
                     .offset = static_cast<uint32_t>(push_constants_.size()),
                     .ptr = std::static_pointer_cast<void>(ptr)});
  }

  void Bake();

  void Bind(VkCommandBuffer cmd = VK_NULL_HANDLE);

  // Re-push constants after modifying data
  void PushConstants(VkCommandBuffer cmd = VK_NULL_HANDLE);

  // Bind descriptor sets to this pipeline's layout
  void BindDescriptorSets(
      VkCommandBuffer cmd,
      const std::vector<std::shared_ptr<DescriptorSet>>& sets);

  struct SpecializationData {
    std::vector<VkSpecializationMapEntry> map_entries;
    size_t data_size;
    void* data;
  };

  struct ShaderInfo {
    std::shared_ptr<Shader> shader;
    SpecializationData specialization;
  };

  PipelineProperties properties_;
  std::vector<ShaderInfo> shaders_;
  std::vector<VkDynamicState> dynamic_states_;
  std::vector<VkFormat> color_formats_;
  VkFormat depth_format_ = VK_FORMAT_UNDEFINED;
  std::vector<std::shared_ptr<DescriptorSetLayout>> descriptor_layouts_;
  VkPipelineLayout layout_{};
  VkPipeline pipeline_{};
  bool has_vertex_binding_ = false;
  std::vector<VkVertexInputBindingDescription>
      vertex_input_binding_descriptions_;
  std::vector<VkVertexInputAttributeDescription> vertex_attribute_descriptions_;
  std::vector<PushConstant> push_constants_;
  bool is_allocated_ = false;
};

}  // namespace wiesel