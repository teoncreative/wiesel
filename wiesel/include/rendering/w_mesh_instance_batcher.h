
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

#include "rendering/w_material.h"
#include "rendering/w_mesh.h"
#include "rendering/w_mesh_renderer.h"
#include "rendering/w_pipeline.h"
#include "rendering/w_renderer.h"
#include "scene/w_components.h"
#include "scene/w_scene.h"
#include "systems/w_particle_system.h"
#include "util/w_utils.h"

namespace wiesel {

// Accumulates visible mesh instances grouped by (mesh, material) and, on
// Flush, writes the transforms into the renderer's instance SSBO and issues
// one vkCmdDrawIndexed per group with instanceCount = group size. A single
// instance of this class should cover exactly one pipeline scope inside a
// pass (caller is responsible for binding the pipeline before Flush).
class MeshInstanceBatcher {
 public:
  MeshInstanceBatcher(Renderer* renderer) : renderer_(renderer) {}

  void Add(const std::shared_ptr<Mesh>& mesh,
           const std::shared_ptr<Material>& material,
           const std::shared_ptr<DescriptorSet>& mesh_descriptor,
           const MatricesUniformData& data) {
    PROFILE_ZONE_SCOPED();
    const uintptr_t key =
        reinterpret_cast<uintptr_t>(mesh.get()) ^
        (reinterpret_cast<uintptr_t>(material.get()) << 1);
    auto& batch = batches_[key];
    if (batch.instances.empty()) {
      batch.mesh = mesh;
      batch.descriptor = mesh_descriptor;
    }
    batch.instances.push_back(data);
  }

  bool Empty() const { return batches_.empty(); }

  // Write accumulated per-instance data to the renderer's instance SSBO and
  // issue an instanced draw per group. Clears state after flushing so the
  // batcher can be reused for another pipeline scope in the same pass.
  void Flush(VkCommandBuffer cmd, Pipeline* pipeline,
             const std::shared_ptr<DescriptorSet>& global_desc,
             const std::shared_ptr<DescriptorSet>& bone_desc,
             const std::shared_ptr<DescriptorSet>& ibl_desc = nullptr) {
    PROFILE_ZONE_SCOPED();
    if (batches_.empty()) {
      return;
    }

    uint32_t total = 0;
    for (auto& kv : batches_) {
      total += static_cast<uint32_t>(kv.second.instances.size());
    }
    MatricesUniformData* dst = nullptr;
    uint32_t base_instance = 0;
    if (!renderer_->ReserveInstanceRange(total, base_instance, dst)) {
      batches_.clear();
      return;
    }

    uint32_t offset = 0;
    for (auto& kv : batches_) {
      auto& batch = kv.second;
      std::memcpy(dst + offset, batch.instances.data(),
                  batch.instances.size() * sizeof(MatricesUniformData));

      VkBuffer vb[] = {batch.mesh->vertex_buffer->buffer_handle_};
      VkDeviceSize offsets[] = {0};
      vkCmdBindVertexBuffers(cmd, 0, 1, vb, offsets);
      vkCmdBindIndexBuffer(cmd, batch.mesh->index_buffer->buffer_handle_, 0,
                           batch.mesh->index_buffer->index_type_);

      if (ibl_desc) {
        VkDescriptorSet sets[4] = {
            batch.descriptor->descriptor_set_, global_desc->descriptor_set_,
            bone_desc->descriptor_set_, ibl_desc->descriptor_set_};
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
                                pipeline->layout_, 0, 4, sets, 0, nullptr);
      } else {
        VkDescriptorSet sets[3] = {batch.descriptor->descriptor_set_,
                                   global_desc->descriptor_set_,
                                   bone_desc->descriptor_set_};
        vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
                                pipeline->layout_, 0, 3, sets, 0, nullptr);
      }

      uint32_t instance_count =
          static_cast<uint32_t>(batch.instances.size());
      uint32_t index_count =
          static_cast<uint32_t>(batch.mesh->indices.size());
      vkCmdDrawIndexed(cmd, index_count, instance_count, 0, 0,
                       base_instance + offset);
      renderer_->UpdateDrawStats(batch.mesh, instance_count);

      offset += instance_count;
    }

    batches_.clear();
  }

 private:
  struct Batch {
    std::shared_ptr<Mesh> mesh;
    std::shared_ptr<DescriptorSet> descriptor;
    std::vector<MatricesUniformData> instances;
  };
  Renderer* renderer_;
  std::unordered_map<uintptr_t, Batch> batches_;
};

// One skinned mesh waiting for its pipeline to be bound.
struct SkinnedMeshDraw {
  SkinnedMeshRendererComponent* renderer;
  const TransformComponent* transform;
  const SkeletalAnimRuntime* skeleton;
  entt::entity entity;
};

// What one pipeline of a mesh pass draws.
struct MeshPassPhase {
  explicit MeshPassPhase(Renderer* renderer) : batcher(renderer) {}

  MeshInstanceBatcher batcher;
  std::vector<SkinnedMeshDraw> skinned;
};

// The draws of a mesh pass grouped by pipeline: the engine's own, or one per
// surface shader, each single and double sided (see SurfacePipelineSet).
using MeshPassPhases = std::map<Pipeline*, MeshPassPhase>;

// The material part of a renderer's per-instance data: texture flags, tint,
// surface parameters. `material` is the one its descriptors were built from.
template <typename T>
MatricesUniformData BuildMaterialInstanceData(
    const T& mr, const std::shared_ptr<Material>& material) {
  MatricesUniformData m{};
  if (material) {
    m.material_flags = material->GetTextureFlags();
  }
  if (mr.material_instance) {
    const auto& props = mr.material_instance->GetResolvedProps();
    m.color_tint = props.color_tint;
    m.material_params = glm::vec4(props.roughness, props.metallic,
                                  props.specular, props.alpha_cutoff);
    m.shader_params = props.shader_params;
  }
  return m;
}

// Per-instance data for a mesh or skinned mesh renderer on an entity.
template <typename T>
MatricesUniformData BuildInstanceData(
    const T& mr, const std::shared_ptr<Material>& material,
    const TransformComponent& transform, entt::entity entity_handle,
    uint32_t scene_index) {
  PROFILE_ZONE_SCOPED();
  MatricesUniformData m = BuildMaterialInstanceData(mr, material);
  m.model_matrix = transform.GetTransformMatrix();
  m.normal_matrix = transform.GetNormalMatrix();
  if (entity_handle != entt::null) {
    m.entity_id = (scene_index << 24) |
                  (static_cast<uint32_t>(entity_handle) + 1);
  }
  return m;
}

// TOCHECK: mesh particles have not been drawn on a GPU yet. Their transforms
// and batching are covered by tests; the geometry, transparency, shadow and
// ray tracing passes that consume them through the two helpers below are not.

// Calls fn(ParticleMeshBatch&, const Renderer::MeshDrawPrep&) for each mesh
// particle batch of the scenes whose mesh is ready to draw.
template <typename Fn>
void ForEachParticleMeshBatch(MultiScene& scenes, Renderer& renderer,
                              Fn&& fn) {
  scenes.ForEachScene([&](Scene& scene) {
    auto* particles = scene.GetSystem<ParticleSystem>();
    if (!particles) {
      return;
    }
    for (ParticleMeshBatch* batch :
         particles->GetMeshBatches(scene, renderer.GetFrameCounter())) {
      Renderer::MeshDrawPrep prep;
      if (renderer.PrepareMesh(batch->binding, prep)) {
        fn(*batch, prep);
      }
    }
  });
}

// Calls add(const MatricesUniformData&) for each particle of a batch.
template <typename Fn>
void ForEachParticleMeshInstance(const ParticleMeshBatch& batch,
                                 const Renderer::MeshDrawPrep& prep,
                                 Fn&& add) {
  MatricesUniformData data =
      BuildMaterialInstanceData(batch.binding, prep.material);
  glm::vec4 material_tint = data.color_tint;
  for (const ParticleMeshInstance& instance : batch.instances) {
    data.model_matrix = instance.transform;
    data.normal_matrix = math::NormalMatrix(instance.transform);
    data.color_tint = material_tint * instance.color;
    if (!prep.transparent) {
      // The opaque passes cut out below half alpha, so a particle fading
      // its alpha would pop out of existence instead.
      data.color_tint.a = material_tint.a;
    }
    add(data);
  }
}

}  // namespace wiesel
