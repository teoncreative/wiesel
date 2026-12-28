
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

#include "rendering/w_draw_order.h"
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

// The descriptor sets every draw of a mesh pass has. Without image based
// lighting `ibl` is null.
struct MeshPassDescriptors {
  std::shared_ptr<DescriptorSet> global;
  std::shared_ptr<DescriptorSet> bone;
  std::shared_ptr<DescriptorSet> ibl;
};

// Draws `count` copies of a level of a mesh with their data from `first` on in
// the renderer's instance buffer. The pipeline is bound already.
inline void DrawMeshInstances(VkCommandBuffer cmd, Renderer& renderer,
                              const Pipeline& pipeline,
                              const std::shared_ptr<Mesh>& mesh,
                              const DescriptorSet& mesh_descriptor,
                              const MeshPassDescriptors& sets, uint32_t first,
                              uint32_t count, uint32_t lod) {
  VkBuffer vb[] = {mesh->vertex_buffer->buffer_handle_};
  VkDeviceSize offsets[] = {0};
  vkCmdBindVertexBuffers(cmd, 0, 1, vb, offsets);
  vkCmdBindIndexBuffer(cmd, mesh->index_buffer->buffer_handle_, 0,
                       mesh->index_buffer->index_type_);
  VkDescriptorSet handles[4] = {
      mesh_descriptor.descriptor_set_, sets.global->descriptor_set_,
      sets.bone->descriptor_set_,
      sets.ibl ? sets.ibl->descriptor_set_ : VK_NULL_HANDLE};
  vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS,
                          pipeline.layout_, 0, sets.ibl ? 4 : 3, handles, 0,
                          nullptr);
  const MeshLod range = mesh->GetLod(lod);
  vkCmdDrawIndexed(cmd, range.index_count, count, range.first_index, 0, first);
  renderer.UpdateDrawStats(*mesh, count, lod);
}

// Accumulates visible mesh instances grouped by (mesh, material, level) and, on
// Flush, writes the transforms into the renderer's instance SSBO and issues
// one vkCmdDrawIndexed per group with instanceCount = group size. A single
// instance of this class should cover exactly one pipeline scope inside a
// pass (caller is responsible for binding the pipeline before Flush). The
// groups come in no particular order, see BlendedMeshDraws for one.
class MeshInstanceBatcher {
 public:
  MeshInstanceBatcher(Renderer* renderer) : renderer_(renderer) {}

  void Add(const std::shared_ptr<Mesh>& mesh,
           const std::shared_ptr<Material>& material,
           const std::shared_ptr<DescriptorSet>& mesh_descriptor,
           const MatricesUniformData& data) {
    PROFILE_ZONE_SCOPED();
    const uint32_t lod =
        renderer_->SelectLod(*mesh, mesh->bounds, data.model_matrix);
    Batch& batch = batches_[{mesh.get(), material.get(), lod}];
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
             const MeshPassDescriptors& sets) {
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

      const auto count = static_cast<uint32_t>(batch.instances.size());
      DrawMeshInstances(cmd, *renderer_, *pipeline, batch.mesh,
                        *batch.descriptor, sets, base_instance + offset, count,
                        std::get<uint32_t>(kv.first));
      offset += count;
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
  std::map<std::tuple<const Mesh*, const Material*, uint32_t>, Batch> batches_;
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

// The blended meshes of a pass, drawn from far to near. Neighbors in that
// order that share mesh, material and pipeline become one instanced draw.
class BlendedMeshDraws {
 public:
  BlendedMeshDraws(Renderer& renderer, const glm::mat4& view)
      : renderer_(renderer), view_(view) {}

  void Add(Pipeline* pipeline, const Renderer::MeshDrawPrep& prep,
           const MatricesUniformData& data) {
    keys_.push_back({Depth(*prep.mesh, data.model_matrix), pipeline,
                     prep.mesh.get(), prep.material.get(),
                     renderer_.SelectLod(*prep.mesh, prep.mesh->bounds,
                                         data.model_matrix)});
    draws_.push_back({pipeline, prep, data, std::nullopt});
  }

  void Add(Pipeline* pipeline, const Renderer::MeshDrawPrep& prep,
           const SkinnedMeshDraw& skinned) {
    // Each of them is a draw of its own, so its key has something no other
    // has.
    keys_.push_back(
        {Depth(*prep.mesh, skinned.transform->GetTransformMatrix()), pipeline,
         prep.mesh.get(), skinned.renderer});
    draws_.push_back({pipeline, prep, {}, skinned});
  }

  void Draw(VkCommandBuffer cmd, const MeshPassDescriptors& sets) {
    PROFILE_ZONE_SCOPED_N("BlendedMeshDraws::Draw");
    if (keys_.empty()) {
      return;
    }
    const DrawOrder order = OrderBackToFront(keys_);
    MatricesUniformData* instances = nullptr;
    uint32_t base = 0;
    if (!renderer_.ReserveInstanceRange(static_cast<uint32_t>(keys_.size()),
                                        base, instances)) {
      return;
    }
    for (size_t i = 0; i < order.draws.size(); i++) {
      instances[i] = draws_[order.draws[i]].data;
    }
    const Pipeline* bound = nullptr;
    for (const DrawRun& run : order.runs) {
      const Item& draw = draws_[order.draws[run.first]];
      if (draw.pipeline != bound) {
        draw.pipeline->Bind(cmd);
        bound = draw.pipeline;
      }
      if (draw.skinned) {
        const SkinnedMeshDraw& skinned = *draw.skinned;
        renderer_.DrawSkinnedMeshRenderer(
            *skinned.renderer, *skinned.transform, skinned.skeleton, false,
            true, skinned.entity, sets.ibl);
      } else {
        DrawMeshInstances(cmd, renderer_, *draw.pipeline, draw.prep.mesh,
                          *draw.prep.geometry_descriptor, sets,
                          base + run.first, run.count,
                          keys_[order.draws[run.first]].lod);
      }
    }
  }

 private:
  struct Item {
    Pipeline* pipeline;
    Renderer::MeshDrawPrep prep;
    MatricesUniformData data;
    std::optional<SkinnedMeshDraw> skinned;
  };

  float Depth(const Mesh& mesh, const glm::mat4& model) const {
    return (view_ * model * glm::vec4(mesh.bounds.Center(), 1.0f)).z;
  }

  Renderer& renderer_;
  glm::mat4 view_;
  std::vector<DrawKey> keys_;
  std::vector<Item> draws_;
};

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
