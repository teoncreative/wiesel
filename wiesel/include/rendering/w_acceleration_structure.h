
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

#include "rendering/w_buffer.h"
#include "rendering/w_mesh.h"
#include "util/w_utils.h"
#include "w_pch.h"

namespace wiesel {

class ComputePipeline;
class Renderer;
class Scene;

struct AccelerationStructure {
  VkAccelerationStructureKHR handle = VK_NULL_HANDLE;
  VkBuffer buffer = VK_NULL_HANDLE;
  VmaAllocation allocation = VK_NULL_HANDLE;
  VkDeviceAddress device_address = 0;
};

class AccelerationStructureManager {
 public:
  explicit AccelerationStructureManager(std::shared_ptr<Renderer> renderer);
  ~AccelerationStructureManager();

  std::shared_ptr<AccelerationStructure> GetOrBuildBLAS(
      std::shared_ptr<Mesh> mesh);
  // Rebuilds the TLAS from the scene's mesh renderers. Skinned meshes are
  // posed on the GPU first, so they are traced as they are drawn.
  void BuildTLAS(VkCommandBuffer cmd, Scene& scene);

  VkAccelerationStructureKHR GetTLAS() const;

  bool HasTLAS() const {
    return tlas_ != nullptr && tlas_->handle != VK_NULL_HANDLE;
  }

 private:
  // BLAS of one skinned mesh instance, built from the positions that
  // skin_positions.comp writes. Posed and refit at most once per frame.
  struct SkinnedBlas {
    std::shared_ptr<Mesh> mesh;
    AccelerationStructure blas;
    VkBuffer positions = VK_NULL_HANDLE;
    VmaAllocation positions_alloc = VK_NULL_HANDLE;
    VkDeviceAddress positions_address = 0;
    VkDeviceSize build_scratch_size = 0;
    VkDeviceSize update_scratch_size = 0;
    uint64_t posed_frame = UINT64_MAX;
    uint64_t used_frame = 0;
    bool built = false;
  };

  // A skinned BLAS due for posing this frame, with the bones to pose it by.
  struct SkinnedPose {
    SkinnedBlas* blas;
    std::shared_ptr<DescriptorSet> bones;
  };

  using SkinnedKey = std::pair<const Scene*, entt::entity>;

  void CreateAS(VkAccelerationStructureTypeKHR type, VkDeviceSize size,
                AccelerationStructure& out);
  void DestroyAS(AccelerationStructure& as);
  // Destroys once the frames that may still trace it are done.
  void DeferDestroyAS(const AccelerationStructure& as);
  void DeferDestroyBuffer(VkBuffer buffer, VmaAllocation allocation);
  VkBuffer CreateScratchBuffer(VkDeviceSize size, VmaAllocation& allocation);

  SkinnedBlas* GetSkinnedBlas(const Scene& scene, entt::entity entity,
                              const std::shared_ptr<Mesh>& mesh);
  bool CreateSkinnedBlas(const std::shared_ptr<Mesh>& mesh, SkinnedBlas& out);
  void ReleaseSkinnedBlas(SkinnedBlas& entry);
  void ReleaseIdleSkinnedBlas(uint64_t frame);
  void EnsureSkinPipeline();
  void EnsureSkinScratch(VkDeviceSize size);
  void PoseSkinnedMeshes(VkCommandBuffer cmd,
                         const std::vector<SkinnedPose>& poses);

  std::shared_ptr<Renderer> renderer_;
  std::unordered_map<Mesh*, std::shared_ptr<AccelerationStructure>> blas_cache_;
  std::shared_ptr<AccelerationStructure> tlas_;

  std::map<SkinnedKey, SkinnedBlas> skinned_blas_;
  std::shared_ptr<ComputePipeline> skin_pipeline_;
  uint64_t skinned_sweep_frame_ = UINT64_MAX;

  // Scratch for the skinned BLAS builds of one BuildTLAS call.
  VkBuffer skin_scratch_buffer_ = VK_NULL_HANDLE;
  VmaAllocation skin_scratch_alloc_ = VK_NULL_HANDLE;
  VkDeviceSize skin_scratch_capacity_ = 0;

  VkBuffer tlas_instance_buffer_ = VK_NULL_HANDLE;
  VmaAllocation tlas_instance_alloc_ = VK_NULL_HANDLE;
  uint32_t tlas_instance_capacity_ = 0;

  VkBuffer tlas_scratch_buffer_ = VK_NULL_HANDLE;
  VmaAllocation tlas_scratch_alloc_ = VK_NULL_HANDLE;
  VkDeviceSize tlas_scratch_capacity_ = 0;
};

}  // namespace wiesel