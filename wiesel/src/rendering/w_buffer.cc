
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "rendering/w_buffer.h"

#include <vk_mem_alloc.h>

#include "w_engine.h"

namespace wiesel {

MemoryBuffer::MemoryBuffer(MemoryType type) : type_(type) {}

MemoryBuffer::~MemoryBuffer() {
  if (type_ == MemoryTypeUniformBuffer) {
    return;
  }
  if (!vma_buffer_) {
    return;
  }
  buffer_handle_ = VK_NULL_HANDLE;
  Engine::renderer()->GetDeletionQueue().Defer(std::move(vma_buffer_));
}

UniformBuffer::UniformBuffer() : MemoryBuffer(MemoryTypeUniformBuffer) {}

UniformBuffer::~UniformBuffer() {
  if (!vma_buffer_) {
    return;
  }
  auto renderer = Engine::renderer();

  // Must unmap before VMA destroys the allocation
  if (data_) {
    vmaUnmapMemory(renderer->GetAllocator(), vma_buffer_->Allocation());
    data_ = nullptr;
  }

  buffer_handle_ = VK_NULL_HANDLE;
  renderer->GetDeletionQueue().Defer(std::move(vma_buffer_));
}

void BonePalette::Set(const std::vector<glm::mat4>& bones) {
  bones_ = bones;
  bones_.resize(std::min<size_t>(bones_.size(), WIESEL_MAX_BONES));
  version_++;
}

const std::shared_ptr<DescriptorSet>& BonePalette::Descriptor() {
  auto renderer = Engine::renderer();
  copies_.resize(Renderer::GetMaxFramesInFlight());
  Copy& copy = copies_[renderer->GetCurrentFrameIndex()];
  if (!copy.buffer) {
    copy.buffer = renderer->CreateUniformBuffer(
        "BonePalette", sizeof(BoneMatricesUniformData));
    copy.descriptor = renderer->CreateBoneDescriptors(copy.buffer);
  }
  if (copy.version != version_) {
    copy.version = version_;
    memcpy(copy.buffer->data_, bones_.data(),
           bones_.size() * sizeof(glm::mat4));
  }
  return copy.descriptor;
}

}  // namespace wiesel
