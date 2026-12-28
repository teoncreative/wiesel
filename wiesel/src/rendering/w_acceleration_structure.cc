
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "rendering/w_acceleration_structure.h"

#include <vk_mem_alloc.h>
#include "rendering/w_mesh_render_utils.h"
#include "rendering/w_mesh_renderer.h"

#include "asset/w_asset_manager.h"
#include "rendering/w_compute_pipeline.h"
#include "rendering/w_deletion_queue.h"
#include "rendering/w_renderer.h"
#include "systems/w_particle_system.h"
#include "scene/w_scene.h"
#include "w_engine.h"

namespace wiesel {

namespace {

// xyz floats per posed vertex, as skin_positions.comp writes them.
constexpr VkDeviceSize kSkinnedPositionStride = 3 * sizeof(float);
// Matches local_size_x in skin_positions.comp.
constexpr uint32_t kSkinGroupSize = 256;
// A skinned BLAS nobody asked for in this many frames is freed.
constexpr uint64_t kSkinnedBlasIdleFrames = 120;
// Refit every frame, so the build has to allow updates.
constexpr VkBuildAccelerationStructureFlagsKHR kSkinnedBlasFlags =
    VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR |
    VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_UPDATE_BIT_KHR;

// Push constants of skin_positions.comp. Offsets are in 32-bit words.
struct SkinPushConstant {
  VkDeviceAddress vertices;
  VkDeviceAddress positions;
  uint32_t vertex_count;
  uint32_t stride_words;
  uint32_t position_word;
  uint32_t bone_indices_word;
  uint32_t bone_weights_word;
  uint32_t padding;
};

static_assert(sizeof(SkinPushConstant) == 40);
static_assert(sizeof(Vertex3D) % 4 == 0 && offsetof(Vertex3D, ppos) % 4 == 0 &&
              offsetof(Vertex3D, bone_indices) % 4 == 0 &&
              offsetof(Vertex3D, bone_weights) % 4 == 0);

// The triangles of `mesh`, with positions read from `vertices`.
VkAccelerationStructureGeometryKHR TriangleGeometry(const Mesh& mesh,
                                                    VkDeviceAddress vertices,
                                                    VkDeviceSize stride) {
  VkAccelerationStructureGeometryKHR geometry{};
  geometry.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
  geometry.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR;
  geometry.flags = VK_GEOMETRY_OPAQUE_BIT_KHR;

  VkAccelerationStructureGeometryTrianglesDataKHR& triangles =
      geometry.geometry.triangles;
  triangles.sType =
      VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR;
  triangles.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
  triangles.vertexData.deviceAddress = vertices;
  triangles.vertexStride = stride;
  triangles.maxVertex = mesh.vertices.size() > 0
                            ? static_cast<uint32_t>(mesh.vertices.size() - 1)
                            : 0;
  triangles.indexType = VK_INDEX_TYPE_UINT32;
  triangles.indexData.deviceAddress = mesh.index_buffer->device_address_;
  return geometry;
}

VkAccelerationStructureBuildGeometryInfoKHR BlasBuildInfo(
    const VkAccelerationStructureGeometryKHR& geometry,
    VkBuildAccelerationStructureFlagsKHR flags) {
  VkAccelerationStructureBuildGeometryInfoKHR info{};
  info.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR;
  info.type = VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
  info.flags = flags;
  info.geometryCount = 1;
  info.pGeometries = &geometry;
  return info;
}

uint32_t TriangleCount(const Mesh& mesh) {
  return static_cast<uint32_t>(mesh.indices.size()) / 3;
}

VkAccelerationStructureInstanceKHR MakeInstance(const glm::mat4& world,
                                                VkDeviceAddress blas) {
  VkAccelerationStructureInstanceKHR instance{};
  glm::mat4 t = glm::transpose(world);
  memcpy(&instance.transform, &t, sizeof(VkTransformMatrixKHR));
  instance.instanceCustomIndex = 0;
  instance.mask = 0xFF;
  instance.instanceShaderBindingTableRecordOffset = 0;
  instance.flags = VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR;
  instance.accelerationStructureReference = blas;
  return instance;
}

// The mesh a renderer component puts in the TLAS, null when it has none yet or
// takes no part in shadows.
template <typename T>
std::shared_ptr<Mesh> TraceableMesh(const T& mr) {
  if (!mr.receive_shadows || !mr.enable_rendering ||
      !mr.model_handle.IsValid()) {
    return nullptr;
  }
  std::shared_ptr<Model> model =
      Engine::asset_manager().GetOrStartLoad<Model>(mr.model_handle);
  if (!model || mr.mesh_index < 0 ||
      mr.mesh_index >= static_cast<int32_t>(model->meshes.size())) {
    return nullptr;
  }
  const std::shared_ptr<Mesh>& mesh = model->meshes[mr.mesh_index];
  if (!mesh->allocated_) {
    return nullptr;
  }
  return mesh;
}

void MemoryBarrier(VkCommandBuffer cmd, VkPipelineStageFlags2 src_stage,
                   VkAccessFlags2 src_access, VkPipelineStageFlags2 dst_stage,
                   VkAccessFlags2 dst_access) {
  VkMemoryBarrier2 barrier{};
  barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
  barrier.srcStageMask = src_stage;
  barrier.srcAccessMask = src_access;
  barrier.dstStageMask = dst_stage;
  barrier.dstAccessMask = dst_access;
  VkDependencyInfo dep{};
  dep.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
  dep.memoryBarrierCount = 1;
  dep.pMemoryBarriers = &barrier;
  vkCmdPipelineBarrier2(cmd, &dep);
}

}  // namespace

AccelerationStructureManager::AccelerationStructureManager(
    std::shared_ptr<Renderer> renderer)
    : renderer_(std::move(renderer)) {}

AccelerationStructureManager::~AccelerationStructureManager() {
  for (auto& [_, blas] : blas_cache_) {
    DestroyAS(*blas);
  }
  blas_cache_.clear();

  for (auto& [_, entry] : skinned_blas_) {
    DestroyAS(entry.blas);
    vmaDestroyBuffer(renderer_->GetAllocator(), entry.positions,
                     entry.positions_alloc);
  }
  skinned_blas_.clear();

  if (tlas_) {
    DestroyAS(*tlas_);
  }

  if (tlas_instance_buffer_ != VK_NULL_HANDLE) {
    vmaDestroyBuffer(renderer_->GetAllocator(), tlas_instance_buffer_,
                     tlas_instance_alloc_);
  }

  if (tlas_scratch_buffer_ != VK_NULL_HANDLE) {
    vmaDestroyBuffer(renderer_->GetAllocator(), tlas_scratch_buffer_,
                     tlas_scratch_alloc_);
  }

  if (skin_scratch_buffer_ != VK_NULL_HANDLE) {
    vmaDestroyBuffer(renderer_->GetAllocator(), skin_scratch_buffer_,
                     skin_scratch_alloc_);
  }
}

void AccelerationStructureManager::CreateAS(VkAccelerationStructureTypeKHR type,
                                            VkDeviceSize size,
                                            AccelerationStructure& out) {
  VkDevice device = renderer_->GetLogicalDevice();
  renderer_->CreateBuffer(
      size,
      VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR |
          VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,
      VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, out.buffer, out.allocation);

  VkAccelerationStructureCreateInfoKHR create_info{};
  create_info.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR;
  create_info.buffer = out.buffer;
  create_info.size = size;
  create_info.type = type;
  WIESEL_CHECK_VKRESULT(renderer_->vkCreateAccelerationStructureKHR()(
      device, &create_info, nullptr, &out.handle));

  VkAccelerationStructureDeviceAddressInfoKHR addr_info{};
  addr_info.sType =
      VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR;
  addr_info.accelerationStructure = out.handle;
  out.device_address = renderer_->vkGetAccelerationStructureDeviceAddressKHR()(
      device, &addr_info);
}

void AccelerationStructureManager::DestroyAS(AccelerationStructure& as) {
  VkDevice device = renderer_->GetLogicalDevice();
  if (as.handle != VK_NULL_HANDLE) {
    renderer_->vkDestroyAccelerationStructureKHR()(device, as.handle, nullptr);
    as.handle = VK_NULL_HANDLE;
  }
  if (as.buffer != VK_NULL_HANDLE) {
    vmaDestroyBuffer(renderer_->GetAllocator(), as.buffer, as.allocation);
    as.buffer = VK_NULL_HANDLE;
    as.allocation = VK_NULL_HANDLE;
  }
}

void AccelerationStructureManager::DeferDestroyAS(
    const AccelerationStructure& as) {
  if (as.handle == VK_NULL_HANDLE && as.buffer == VK_NULL_HANDLE) {
    return;
  }
  std::shared_ptr<Renderer> renderer = renderer_;
  renderer_->GetDeletionQueue().Push([renderer, as]() {
    if (as.handle != VK_NULL_HANDLE) {
      renderer->vkDestroyAccelerationStructureKHR()(
          renderer->GetLogicalDevice(), as.handle, nullptr);
    }
    if (as.buffer != VK_NULL_HANDLE) {
      vmaDestroyBuffer(renderer->GetAllocator(), as.buffer, as.allocation);
    }
  });
}

void AccelerationStructureManager::DeferDestroyBuffer(
    VkBuffer buffer, VmaAllocation allocation) {
  if (buffer == VK_NULL_HANDLE) {
    return;
  }
  std::shared_ptr<Renderer> renderer = renderer_;
  renderer_->GetDeletionQueue().Push([renderer, buffer, allocation]() {
    vmaDestroyBuffer(renderer->GetAllocator(), buffer, allocation);
  });
}

VkBuffer AccelerationStructureManager::CreateScratchBuffer(
    VkDeviceSize size, VmaAllocation& allocation) {
  VkBuffer buffer;
  // Scratch buffers must be aligned to minAccelerationStructureScratchOffsetAlignment
  VkDeviceSize scratch_alignment =
      renderer_->GetASProperties()
          .minAccelerationStructureScratchOffsetAlignment;
  renderer_->CreateBuffer(size,
                          VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                              VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT,
                          VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, buffer,
                          allocation, scratch_alignment);
  return buffer;
}

std::shared_ptr<AccelerationStructure>
AccelerationStructureManager::GetOrBuildBLAS(std::shared_ptr<Mesh> mesh) {
  auto it = blas_cache_.find(mesh.get());
  if (it != blas_cache_.end()) {
    return it->second;
  }

  if (!mesh->allocated_ || !mesh->vertex_buffer || !mesh->index_buffer) {
    return nullptr;
  }

  VkDevice device = renderer_->GetLogicalDevice();

  VkAccelerationStructureGeometryKHR geometry = TriangleGeometry(
      *mesh, mesh->vertex_buffer->device_address_, sizeof(Vertex3D));
  VkAccelerationStructureBuildGeometryInfoKHR build_info = BlasBuildInfo(
      geometry, VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR);
  uint32_t primitive_count = TriangleCount(*mesh);

  VkAccelerationStructureBuildSizesInfoKHR size_info{};
  size_info.sType =
      VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR;
  renderer_->vkGetAccelerationStructureBuildSizesKHR()(
      device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &build_info,
      &primitive_count, &size_info);

  auto blas = std::make_shared<AccelerationStructure>();
  CreateAS(VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR,
           size_info.accelerationStructureSize, *blas);

  // Create scratch buffer
  VmaAllocation scratch_alloc;
  VkBuffer scratch_buffer =
      CreateScratchBuffer(size_info.buildScratchSize, scratch_alloc);

  VkBufferDeviceAddressInfo scratch_addr_info{};
  scratch_addr_info.sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO;
  scratch_addr_info.buffer = scratch_buffer;
  VkDeviceAddress scratch_addr =
      vkGetBufferDeviceAddress(device, &scratch_addr_info);

  // Build
  build_info.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
  build_info.dstAccelerationStructure = blas->handle;
  build_info.scratchData.deviceAddress = scratch_addr;

  VkAccelerationStructureBuildRangeInfoKHR range_info{};
  range_info.primitiveCount = primitive_count;
  const VkAccelerationStructureBuildRangeInfoKHR* range_ptr = &range_info;

  // Single-time command for BLAS build
  VkCommandBuffer cmd = renderer_->BeginSingleTimeCommands();
  renderer_->vkCmdBuildAccelerationStructuresKHR()(cmd, 1, &build_info,
                                                   &range_ptr);
  renderer_->EndSingleTimeCommands(cmd);

  // Cleanup scratch
  vmaDestroyBuffer(renderer_->GetAllocator(), scratch_buffer, scratch_alloc);

  blas_cache_[mesh.get()] = blas;
  return blas;
}

// TOCHECK: the skinned path below (GetSkinnedBlas through PoseSkinnedMeshes)
// and skin_positions.comp were written without a GPU at hand. Shadows of a
// posed character have since looked right in the editor, but nobody has read
// the validation output for it. Mesh particle instances are newer still.

AccelerationStructureManager::SkinnedBlas*
AccelerationStructureManager::GetSkinnedBlas(
    const Scene& scene, entt::entity entity,
    const std::shared_ptr<Mesh>& mesh) {
  SkinnedKey key{&scene, entity};
  auto it = skinned_blas_.find(key);
  if (it != skinned_blas_.end() && it->second.mesh != mesh) {
    // The entity now renders another mesh.
    ReleaseSkinnedBlas(it->second);
    skinned_blas_.erase(it);
    it = skinned_blas_.end();
  }
  if (it == skinned_blas_.end()) {
    SkinnedBlas entry;
    if (!CreateSkinnedBlas(mesh, entry)) {
      return nullptr;
    }
    it = skinned_blas_.emplace(key, std::move(entry)).first;
  }
  it->second.used_frame = renderer_->GetFrameCounter();
  return &it->second;
}

bool AccelerationStructureManager::CreateSkinnedBlas(
    const std::shared_ptr<Mesh>& mesh, SkinnedBlas& out) {
  if (!mesh->vertex_buffer || !mesh->index_buffer || mesh->vertices.empty() ||
      mesh->indices.empty()) {
    return false;
  }
  VkDevice device = renderer_->GetLogicalDevice();

  renderer_->CreateBuffer(
      mesh->vertices.size() * kSkinnedPositionStride,
      VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
          VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT |
          VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR,
      VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, out.positions, out.positions_alloc);
  VkBufferDeviceAddressInfo addr_info{};
  addr_info.sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO;
  addr_info.buffer = out.positions;
  out.positions_address = vkGetBufferDeviceAddress(device, &addr_info);

  VkAccelerationStructureGeometryKHR geometry =
      TriangleGeometry(*mesh, out.positions_address, kSkinnedPositionStride);
  VkAccelerationStructureBuildGeometryInfoKHR build_info =
      BlasBuildInfo(geometry, kSkinnedBlasFlags);
  uint32_t primitive_count = TriangleCount(*mesh);

  VkAccelerationStructureBuildSizesInfoKHR size_info{};
  size_info.sType =
      VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR;
  renderer_->vkGetAccelerationStructureBuildSizesKHR()(
      device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &build_info,
      &primitive_count, &size_info);

  CreateAS(VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR,
           size_info.accelerationStructureSize, out.blas);
  out.build_scratch_size = size_info.buildScratchSize;
  out.update_scratch_size = size_info.updateScratchSize;
  out.mesh = mesh;
  return true;
}

void AccelerationStructureManager::ReleaseSkinnedBlas(SkinnedBlas& entry) {
  DeferDestroyAS(entry.blas);
  DeferDestroyBuffer(entry.positions, entry.positions_alloc);
  entry = {};
}

void AccelerationStructureManager::ReleaseIdleSkinnedBlas(uint64_t frame) {
  for (auto it = skinned_blas_.begin(); it != skinned_blas_.end();) {
    if (frame - it->second.used_frame > kSkinnedBlasIdleFrames) {
      ReleaseSkinnedBlas(it->second);
      it = skinned_blas_.erase(it);
    } else {
      ++it;
    }
  }
}

void AccelerationStructureManager::EnsureSkinPipeline() {
  if (skin_pipeline_) {
    return;
  }
  // Created on first use: the manager exists before the descriptor layouts.
  std::shared_ptr<Shader> shader = renderer_->CreateShader(
      {ShaderTypeCompute, ShaderLangGLSL, "main", ShaderSourceSource,
       "engine://shaders/skin_positions.comp"});
  skin_pipeline_ = std::make_shared<ComputePipeline>(renderer_);
  skin_pipeline_->SetShader(shader);
  skin_pipeline_->AddInputLayout(renderer_->GetDescriptorLayout("Bone"));
  skin_pipeline_->SetPushConstantSize(sizeof(SkinPushConstant));
  skin_pipeline_->Bake();
}

void AccelerationStructureManager::EnsureSkinScratch(VkDeviceSize size) {
  if (size <= skin_scratch_capacity_) {
    return;
  }
  // The previous frame's builds may still be running on the old one.
  DeferDestroyBuffer(skin_scratch_buffer_, skin_scratch_alloc_);
  skin_scratch_buffer_ = CreateScratchBuffer(size, skin_scratch_alloc_);
  skin_scratch_capacity_ = size;
}

void AccelerationStructureManager::PoseSkinnedMeshes(
    VkCommandBuffer cmd, const std::vector<SkinnedPose>& poses) {
  if (poses.empty()) {
    return;
  }
  PROFILE_ZONE_SCOPED();
  EnsureSkinPipeline();

  // Skin every mesh into its position buffer.
  skin_pipeline_->Bind(cmd);
  for (const SkinnedPose& pose : poses) {
    const Mesh& mesh = *pose.blas->mesh;
    SkinPushConstant push{};
    push.vertices = mesh.vertex_buffer->device_address_;
    push.positions = pose.blas->positions_address;
    push.vertex_count = static_cast<uint32_t>(mesh.vertices.size());
    push.stride_words = sizeof(Vertex3D) / 4;
    push.position_word = offsetof(Vertex3D, ppos) / 4;
    push.bone_indices_word = offsetof(Vertex3D, bone_indices) / 4;
    push.bone_weights_word = offsetof(Vertex3D, bone_weights) / 4;
    skin_pipeline_->BindDescriptorSet(cmd, pose.bones->descriptor_set_);
    skin_pipeline_->PushConstants(cmd, push);
    vkCmdDispatch(
        cmd, (push.vertex_count + kSkinGroupSize - 1) / kSkinGroupSize, 1, 1);
  }
  MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT,
                VK_ACCESS_2_SHADER_WRITE_BIT,
                VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,
                VK_ACCESS_2_SHADER_READ_BIT);

  // Each build gets its own slice of the scratch buffer.
  VkDeviceSize alignment = std::max<VkDeviceSize>(
      renderer_->GetASProperties()
          .minAccelerationStructureScratchOffsetAlignment,
      1);
  std::vector<VkDeviceSize> scratch_offsets;
  scratch_offsets.reserve(poses.size());
  VkDeviceSize scratch_size = 0;
  for (const SkinnedPose& pose : poses) {
    VkDeviceSize needed = pose.blas->built ? pose.blas->update_scratch_size
                                           : pose.blas->build_scratch_size;
    scratch_offsets.push_back(scratch_size);
    scratch_size += (needed + alignment - 1) / alignment * alignment;
  }
  EnsureSkinScratch(scratch_size);
  VkBufferDeviceAddressInfo scratch_addr_info{};
  scratch_addr_info.sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO;
  scratch_addr_info.buffer = skin_scratch_buffer_;
  VkDeviceAddress scratch_addr = vkGetBufferDeviceAddress(
      renderer_->GetLogicalDevice(), &scratch_addr_info);

  // Build new ones, refit the rest in place.
  std::vector<VkAccelerationStructureGeometryKHR> geometries(poses.size());
  std::vector<VkAccelerationStructureBuildGeometryInfoKHR> infos(poses.size());
  std::vector<VkAccelerationStructureBuildRangeInfoKHR> ranges(poses.size());
  std::vector<const VkAccelerationStructureBuildRangeInfoKHR*> range_ptrs(
      poses.size());
  for (size_t i = 0; i < poses.size(); i++) {
    SkinnedBlas& entry = *poses[i].blas;
    geometries[i] = TriangleGeometry(*entry.mesh, entry.positions_address,
                                     kSkinnedPositionStride);
    infos[i] = BlasBuildInfo(geometries[i], kSkinnedBlasFlags);
    if (entry.built) {
      infos[i].mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_UPDATE_KHR;
      infos[i].srcAccelerationStructure = entry.blas.handle;
    } else {
      infos[i].mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
    }
    infos[i].dstAccelerationStructure = entry.blas.handle;
    infos[i].scratchData.deviceAddress = scratch_addr + scratch_offsets[i];
    ranges[i].primitiveCount = TriangleCount(*entry.mesh);
    range_ptrs[i] = &ranges[i];
    entry.built = true;
  }
  renderer_->vkCmdBuildAccelerationStructuresKHR()(
      cmd, static_cast<uint32_t>(infos.size()), infos.data(),
      range_ptrs.data());

  // The TLAS build reads them. A later skinned batch reuses the scratch.
  MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,
                VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR,
                VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,
                VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR |
                    VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR);
}

void AccelerationStructureManager::BuildTLAS(VkCommandBuffer cmd,
                                             Scene& scene) {
  VkDevice device = renderer_->GetLogicalDevice();

  uint64_t frame = renderer_->GetFrameCounter();
  if (frame != skinned_sweep_frame_) {
    skinned_sweep_frame_ = frame;
    ReleaseIdleSkinnedBlas(frame);
  }

  // Collect instances
  std::vector<VkAccelerationStructureInstanceKHR> instances;
  std::vector<SkinnedPose> poses;

  for (const auto& entity :
       scene.GetAllEntitiesWith<MeshRendererComponent, TransformComponent>()) {
    auto& mr = scene.GetComponent<MeshRendererComponent>(entity);
    auto& transform = scene.GetComponent<TransformComponent>(entity);

    std::shared_ptr<Mesh> mesh = TraceableMesh(mr);
    if (!mesh) {
      continue;
    }
    std::shared_ptr<AccelerationStructure> blas = GetOrBuildBLAS(mesh);
    if (!blas) {
      continue;
    }
    instances.push_back(
        MakeInstance(transform.GetTransformMatrix(), blas->device_address));
  }

  for (const auto& entity :
       scene.GetAllEntitiesWith<SkinnedMeshRendererComponent,
                                TransformComponent>()) {
    auto& mr = scene.GetComponent<SkinnedMeshRendererComponent>(entity);

    std::shared_ptr<Mesh> mesh = TraceableMesh(mr);
    if (!mesh) {
      continue;
    }

    // Use skeleton root's transform for skinned meshes
    const TransformComponent* draw_transform =
        &scene.GetComponent<TransformComponent>(entity);
    const SkeletalAnimRuntime* skel = nullptr;
    ResolveSkeletonRoot(scene, mr, draw_transform, skel);

    // With bones the mesh gets its own posed BLAS, without it is traced in
    // its bind pose like a static mesh.
    VkDeviceAddress blas_address = 0;
    SkinnedBlas* skinned = (skel && skel->palette)
                               ? GetSkinnedBlas(scene, entity, mesh)
                               : nullptr;
    if (skinned) {
      if (skinned->posed_frame != frame) {
        skinned->posed_frame = frame;
        poses.push_back({skinned, skel->palette->Descriptor()});
      }
      blas_address = skinned->blas.device_address;
    } else {
      std::shared_ptr<AccelerationStructure> blas = GetOrBuildBLAS(mesh);
      if (!blas) {
        continue;
      }
      blas_address = blas->device_address;
    }
    instances.push_back(
        MakeInstance(draw_transform->GetTransformMatrix(), blas_address));
  }

  // Mesh particles, each an instance of its effect's mesh.
  if (auto* particles = scene.GetSystem<ParticleSystem>()) {
    for (ParticleMeshBatch* batch : particles->GetMeshBatches(scene, frame)) {
      std::shared_ptr<Mesh> mesh = TraceableMesh(batch->binding);
      std::shared_ptr<AccelerationStructure> blas =
          mesh ? GetOrBuildBLAS(mesh) : nullptr;
      if (!blas) {
        continue;
      }
      for (const ParticleMeshInstance& instance : batch->instances) {
        instances.push_back(
            MakeInstance(instance.transform, blas->device_address));
      }
    }
  }

  PoseSkinnedMeshes(cmd, poses);

  // The old TLAS stays until the in-flight frames that trace it are done.
  if (tlas_) {
    DeferDestroyAS(*tlas_);
    tlas_ = nullptr;
  }
  if (instances.empty()) {
    // No geometry to trace against
    return;
  }

  // Ensure instance buffer is large enough
  VkDeviceSize instances_size =
      sizeof(VkAccelerationStructureInstanceKHR) * instances.size();
  if (instances.size() > tlas_instance_capacity_) {
    // Earlier frames may still build from the old one.
    DeferDestroyBuffer(tlas_instance_buffer_, tlas_instance_alloc_);
    renderer_->CreateBuffer(
        instances_size,
        VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT |
            VK_BUFFER_USAGE_TRANSFER_DST_BIT |
            VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR,
        VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, tlas_instance_buffer_,
        tlas_instance_alloc_);
    tlas_instance_capacity_ = static_cast<uint32_t>(instances.size());
  }

  // Recorded, so that neither an earlier frame nor another camera of this one
  // builds from it.
  MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,
                VK_ACCESS_2_SHADER_READ_BIT, VK_PIPELINE_STAGE_2_COPY_BIT,
                VK_ACCESS_2_TRANSFER_WRITE_BIT);
  Renderer::RecordBufferWrite(cmd, tlas_instance_buffer_, instances.data(),
                              instances_size);
  MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_COPY_BIT,
                VK_ACCESS_2_TRANSFER_WRITE_BIT,
                VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,
                VK_ACCESS_2_SHADER_READ_BIT);

  VkBufferDeviceAddressInfo instance_addr_info{};
  instance_addr_info.sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO;
  instance_addr_info.buffer = tlas_instance_buffer_;
  VkDeviceAddress instance_addr =
      vkGetBufferDeviceAddress(device, &instance_addr_info);

  // Geometry for TLAS
  VkAccelerationStructureGeometryInstancesDataKHR instances_data{};
  instances_data.sType =
      VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR;
  instances_data.data.deviceAddress = instance_addr;

  VkAccelerationStructureGeometryKHR geometry{};
  geometry.sType = VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR;
  geometry.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR;
  geometry.geometry.instances = instances_data;

  uint32_t instance_count = static_cast<uint32_t>(instances.size());

  // Query build sizes
  VkAccelerationStructureBuildGeometryInfoKHR build_info{};
  build_info.sType =
      VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR;
  build_info.type = VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR;
  build_info.flags = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR;
  build_info.geometryCount = 1;
  build_info.pGeometries = &geometry;

  VkAccelerationStructureBuildSizesInfoKHR size_info{};
  size_info.sType =
      VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR;
  renderer_->vkGetAccelerationStructureBuildSizesKHR()(
      device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &build_info,
      &instance_count, &size_info);

  tlas_ = std::make_shared<AccelerationStructure>();
  CreateAS(VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR,
           size_info.accelerationStructureSize, *tlas_);

  // Persistent scratch buffer (grows as needed, survives until next frame)
  if (size_info.buildScratchSize > tlas_scratch_capacity_) {
    // The previous frame's build may still be running on the old one.
    DeferDestroyBuffer(tlas_scratch_buffer_, tlas_scratch_alloc_);
    tlas_scratch_buffer_ =
        CreateScratchBuffer(size_info.buildScratchSize, tlas_scratch_alloc_);
    tlas_scratch_capacity_ = size_info.buildScratchSize;
  }

  VkBufferDeviceAddressInfo scratch_addr_info{};
  scratch_addr_info.sType = VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO;
  scratch_addr_info.buffer = tlas_scratch_buffer_;
  VkDeviceAddress scratchAddr =
      vkGetBufferDeviceAddress(device, &scratch_addr_info);

  // Build TLAS
  build_info.mode = VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR;
  build_info.dstAccelerationStructure = tlas_->handle;
  build_info.scratchData.deviceAddress = scratchAddr;

  VkAccelerationStructureBuildRangeInfoKHR range_info{};
  range_info.primitiveCount = instance_count;
  const VkAccelerationStructureBuildRangeInfoKHR* pRangeInfo = &range_info;

  renderer_->vkCmdBuildAccelerationStructuresKHR()(cmd, 1, &build_info,
                                                   &pRangeInfo);

  // Rays read it, and the build of another camera uses the same scratch.
  MemoryBarrier(cmd, VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,
                VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR,
                VK_PIPELINE_STAGE_2_RAY_TRACING_SHADER_BIT_KHR |
                    VK_PIPELINE_STAGE_2_ACCELERATION_STRUCTURE_BUILD_BIT_KHR,
                VK_ACCESS_2_ACCELERATION_STRUCTURE_READ_BIT_KHR |
                    VK_ACCESS_2_ACCELERATION_STRUCTURE_WRITE_BIT_KHR);
}

VkAccelerationStructureKHR AccelerationStructureManager::GetTLAS() const {
  return tlas_ ? tlas_->handle : VK_NULL_HANDLE;
}

}  // namespace wiesel
