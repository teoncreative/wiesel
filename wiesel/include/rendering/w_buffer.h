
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

#include "rendering/w_vma.h"
#include "w_pch.h"

namespace wiesel {
enum MemoryType {
  MemoryTypeVertexBuffer,
  MemoryTypeIndexBuffer,
  MemoryTypeUniformBuffer
};

class MemoryBuffer {
 public:
  explicit MemoryBuffer(MemoryType type);
  virtual ~MemoryBuffer();

  MemoryType type_;
  VkBuffer buffer_handle_ = VK_NULL_HANDLE;
  std::unique_ptr<VmaBuffer> vma_buffer_;
  uint32_t size_ = 0;
  VkDeviceAddress device_address_ = 0;
};

class IndexBuffer : public MemoryBuffer {
 public:
  IndexBuffer() : MemoryBuffer(MemoryTypeIndexBuffer) {}

  ~IndexBuffer() override {}

  VkIndexType index_type_;
};

class UniformBuffer : public MemoryBuffer {
 public:
  UniformBuffer();
  ~UniformBuffer() override;

  void* data_ = nullptr;
};

class DescriptorSet;

// The bones of a rig as shaders read them. A rig is posed while the frames
// before are still being drawn, so every frame in flight has its own copy.
class BonePalette {
 public:
  // Keeps the matrices for the frames to come.
  void Set(const std::vector<glm::mat4>& bones);

  const std::vector<glm::mat4>& bones() const { return bones_; }

  // The copy of the frame being recorded, brought up to date. Only between
  // Renderer::BeginRender and the end of that frame.
  const std::shared_ptr<DescriptorSet>& Descriptor();

 private:
  struct Copy {
    std::shared_ptr<UniformBuffer> buffer;
    std::shared_ptr<DescriptorSet> descriptor;
    uint64_t version = 0;
  };

  std::vector<glm::mat4> bones_;
  uint64_t version_ = 0;
  std::vector<Copy> copies_;
};

}  // namespace wiesel
