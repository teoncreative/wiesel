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

#include "asset/w_asset_handle.h"
#include "rendering/w_buffer.h"
#include "rendering/w_descriptor.h"
#include "rendering/w_material.h"

namespace wiesel {

// Per-entity component for rendering a single static mesh.
// Each mesh from an imported model gets its own entity with this component.
struct MeshRendererComponent {
  AssetHandle model_handle;  // shared Model asset (for mesh geometry access)
  int32_t mesh_index = -1;   // which mesh in the Model's meshes array

  bool enable_rendering = true;
  bool receive_shadows = true;

  // Material for this mesh
  AssetHandle material_handle;
  std::shared_ptr<MaterialInstance> material_instance;
  // What the descriptors below were built from: the material object and its
  // texture_version at the time. The pointer is compared, never followed.
  const Material* descriptor_material = nullptr;
  uint32_t material_version = 0;
  // Renderer::GetInstanceBufferGeneration() they were built against.
  uint32_t descriptor_generation = 0;

  // Per-mesh GPU resources (lazily allocated by renderer).
  // Transform data lives in the renderer's global instance SSBO, not here.
  std::shared_ptr<DescriptorSet> geometry_descriptor;
  std::shared_ptr<DescriptorSet> shadow_descriptor;
  bool gpu_allocated = false;

  // Frame in which CheckMeshRendererTextureChanges last ran. Used to avoid
  // redundant texture-slot resolves across the many per-pass iterations.
  uint64_t last_texture_check_frame = UINT64_MAX;
};

// Per-entity component for rendering a single skinned (bone-animated) mesh.
// References a skeleton root entity that owns the AnimatorComponent and bone UBO.
struct SkinnedMeshRendererComponent {
  AssetHandle model_handle;
  int32_t mesh_index = -1;

  bool enable_rendering = true;
  bool receive_shadows = true;

  // Material for this mesh
  AssetHandle material_handle;
  std::shared_ptr<MaterialInstance> material_instance;
  // What the descriptors below were built from: the material object and its
  // texture_version at the time. The pointer is compared, never followed.
  const Material* descriptor_material = nullptr;
  uint32_t material_version = 0;
  // Renderer::GetInstanceBufferGeneration() they were built against.
  uint32_t descriptor_generation = 0;

  std::shared_ptr<DescriptorSet> geometry_descriptor;
  std::shared_ptr<DescriptorSet> shadow_descriptor;
  bool gpu_allocated = false;

  uint64_t last_texture_check_frame = UINT64_MAX;

  // Reference to the root entity that owns AnimatorComponent + SkeletalAnimRuntime.
  // The bone UBO and descriptor live on that entity's SkeletalAnimRuntime.
  entt::entity skeleton_root = entt::null;
};

// The per-entity overrides of a mesh renderer, created on first use.
template <typename T>
MaterialInstance& EnsureMaterialInstance(T& mr) {
  if (!mr.material_instance) {
    mr.material_instance = std::make_shared<MaterialInstance>();
  }
  return *mr.material_instance;
}

}  // namespace wiesel
