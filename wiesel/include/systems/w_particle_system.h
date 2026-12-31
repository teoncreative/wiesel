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
#include <glm/glm.hpp>
#include <memory>
#include <span>
#include <unordered_map>

#include "asset/w_asset_handle.h"
#include "particles/w_particle_emitter.h"
#include "particles/w_particle_stats.h"
#include "particles/w_trail.h"
#include "rendering/w_mesh_renderer.h"
#include "systems/w_system.h"

namespace wiesel {

// The mesh particles of one effect in a scene, whichever emitters they come
// from. `binding` stands in for a mesh renderer: it names the mesh and
// material, and the renderer keeps their descriptors on it.
struct ParticleMeshBatch {
  MeshRendererComponent binding;
  std::vector<ParticleMeshInstance> instances;
  std::shared_ptr<const ParticleEffectData> effect;
  uint64_t used_frame = 0;
};

// Simulates every particle emitter in a scene: the ones on entities, and a
// pool of entity-less ones that serve one-shot effects fired from scripts.
class ParticleSystem : public ISystem {
 public:
  ParticleSystem();
  ~ParticleSystem() override;

  void Update(Scene& scene, float delta_time) override;

  const char* GetName() const override { return "Particle"; }

  // After TransformSystem (800), so emitters see this frame's matrices.
  int GetPriority() const override { return 850; }

  // Simulates only the listed emitter entities and drops the state of every
  // other one. For the editor outside play mode, where Update does not run.
  // Stop actions are ignored, so a preview never deletes an entity.
  void UpdatePreview(Scene& scene, std::span<const entt::entity> entities,
                     float delta_time);

  // The emitter behind an entity's ParticleEmitterComponent, created and
  // bound to its effect on first use. Null without the component.
  ParticleEmitter* GetEmitter(Scene& scene, entt::entity entity);

  // Emits particles of an effect at params.position with no entity involved.
  void EmitAt(AssetHandle effect, const ParticleEmitParams& params);

  // Plays an effect's emission once at a position, with its shape's +Y along
  // `direction`. A looping effect plays a single cycle.
  void PlayAt(AssetHandle effect, const glm::vec3& position,
              const glm::vec3& direction);

  // Starts a trail that looks like the trails of an effect and is fed
  // points through its handle (see TrailSet). `width` is in world units,
  // before the effect's width curve.
  TrailHandle BeginTrail(AssetHandle effect, float width,
                         const glm::vec4& tint);

  TrailSet& trails() { return trails_; }
  const TrailSet& trails() const { return trails_; }

  // Drops all simulation state in the scene.
  void Reset(Scene& scene);

  // Calls fn(const ParticleEmitter&) for each pooled one-shot emitter.
  template <typename Fn>
  void ForEachPooled(Fn&& fn) const {
    for (const auto& [handle, pooled] : pool_) {
      fn(*pooled.emitter);
    }
  }

  bool HasPooledEmitters() const { return !pool_.empty(); }

  // The scene's mesh mode particles, one batch per effect. Gathered on the
  // first call with a new `frame` and shared by every pass that draws or
  // traces them. Only batches with particles are returned.
  const std::vector<ParticleMeshBatch*>& GetMeshBatches(Scene& scene,
                                                        uint64_t frame);

  // Appends the particles of the scene that shine.
  void AppendLights(Scene& scene, std::vector<ParticleLight>& out) const;

  // What the scene's emitters dropped at their limits since the last reset.
  // Kept here because pooled emitters come and go.
  const ParticleDropStats& GetDropStats() const { return drop_stats_; }
  void ResetDropStats() { drop_stats_ = {}; }

  // Live particles of the scene, those in the pool included.
  uint32_t GetParticleCount(Scene& scene) const;
  // Live particles in the pool, sub-emitters included.
  uint32_t GetPooledParticleCount() const;

 private:
  struct PooledEmitter {
    std::unique_ptr<ParticleEmitter> emitter;
    float idle_time = 0.0f;
  };

  ParticleEmitter* GetPooled(AssetHandle effect);
  void SimulateEntity(Scene& scene, entt::entity entity, float delta_time,
                      const ParticleSimContext& context);
  void SimulatePool(float delta_time, const ParticleSimContext& context);

  std::unordered_map<AssetHandle, PooledEmitter> pool_;

  ParticleDropStats drop_stats_;
  TrailSet trails_;

  void GatherMeshBatches(Scene& scene, uint64_t frame);
  void GatherMeshEmitter(const ParticleEmitter& emitter, const glm::vec4& tint);

  // Calls fn(const ParticleEmitter&, const glm::vec4& tint) for every emitter
  // of the scene, each sub-emitter on its own, since it runs its own effect.
  template <typename Fn>
  void ForEachEmitter(Scene& scene, Fn&& fn) const;

  std::unordered_map<const ParticleEffectData*, ParticleMeshBatch>
      mesh_batches_;
  std::vector<ParticleMeshBatch*> active_mesh_batches_;
  uint64_t mesh_frame_ = UINT64_MAX;
};

}  // namespace wiesel
