//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "systems/w_particle_system.h"

#include <algorithm>

#include "asset/w_asset_manager.h"
#include "particles/w_particle_component.h"
#include "particles/w_particle_emitter.h"
#include "physics/w_collider.h"
#include "physics/w_physics_world.h"
#include "scene/w_scene.h"
#include "w_engine.h"

namespace wiesel {

namespace {

// A pooled emitter with nothing alive is dropped after this long.
constexpr float kPoolIdleSeconds = 10.0f;
// Bodies a single particle ray may skip before giving up.
constexpr int kMaxFilteredHits = 4;
// A mesh batch without particles for this many frames is dropped.
constexpr uint64_t kMeshBatchIdleFrames = 600;

// Group and trigger flag of whatever collider the entity carries.
bool GetColliderInfo(entt::registry& registry, entt::entity entity,
                     uint16_t& out_group, bool& out_trigger) {
  if (auto* box = registry.try_get<BoxColliderComponent>(entity)) {
    out_group = box->collision_group;
    out_trigger = box->is_trigger;
    return true;
  }
  if (auto* sphere = registry.try_get<SphereColliderComponent>(entity)) {
    out_group = sphere->collision_group;
    out_trigger = sphere->is_trigger;
    return true;
  }
  if (auto* capsule = registry.try_get<CapsuleColliderComponent>(entity)) {
    out_group = capsule->collision_group;
    out_trigger = capsule->is_trigger;
    return true;
  }
  if (auto* mesh = registry.try_get<MeshColliderComponent>(entity)) {
    out_group = mesh->collision_group;
    out_trigger = mesh->is_trigger;
    return true;
  }
  if (auto* field = registry.try_get<HeightfieldColliderComponent>(entity)) {
    out_group = field->collision_group;
    out_trigger = false;
    return true;
  }
  return false;
}

// Particle collisions against the scene's physics world. PhysicsWorld's own
// mask overload does not filter yet, so triggers and masked-out groups are
// skipped here by casting on from each rejected hit.
class PhysicsCollisionQuery : public ParticleCollisionQuery {
 public:
  explicit PhysicsCollisionQuery(Scene& scene) : scene_(scene) {}

  bool Raycast(const glm::vec3& from, const glm::vec3& to,
               uint16_t collision_mask, glm::vec3& out_point,
               glm::vec3& out_normal) const override {
    const PhysicsWorld& world = scene_.GetPhysicsWorld();
    entt::registry& registry = scene_.GetRegistry();
    glm::vec3 start = from;
    entt::entity ignore = entt::null;
    for (int i = 0; i < kMaxFilteredHits; i++) {
      RaycastHit hit;
      if (!world.Raycast(start, to, hit, ignore)) {
        return false;
      }
      uint16_t group = CollisionGroupDefault;
      bool trigger = false;
      if (registry.valid(hit.entity)) {
        GetColliderInfo(registry, hit.entity, group, trigger);
      }
      if (!trigger && (group & collision_mask) != 0) {
        out_point = hit.point;
        out_normal = hit.normal;
        return true;
      }
      start = hit.point;
      ignore = hit.entity;
    }
    return false;
  }

 private:
  Scene& scene_;
};

ParticleSimContext MakeContext(Scene& scene,
                               const ParticleCollisionQuery& collision) {
  ParticleSimContext context;
  context.gravity = scene.GetPhysicsWorld().GetGravity();
  context.collision = &collision;
  context.resolve_effect = [](AssetHandle handle) {
    return Engine::asset_manager().GetOrStartLoad<ParticleEffectData>(handle);
  };
  return context;
}

}  // namespace

ParticleEmitterRuntime::ParticleEmitterRuntime() = default;
ParticleEmitterRuntime::~ParticleEmitterRuntime() = default;
ParticleEmitterRuntime::ParticleEmitterRuntime(
    ParticleEmitterRuntime&&) noexcept = default;
ParticleEmitterRuntime& ParticleEmitterRuntime::operator=(
    ParticleEmitterRuntime&&) noexcept = default;

ParticleSystem::ParticleSystem() = default;
ParticleSystem::~ParticleSystem() = default;

void ParticleSystem::Update(Scene& scene, float delta_time) {
  PROFILE_ZONE_SCOPED_N("ParticleSystem::Update");
  entt::registry& registry = scene.GetRegistry();

  // A component removed at runtime leaves its simulation state behind.
  std::vector<entt::entity> orphans;
  for (entt::entity entity : registry.view<ParticleEmitterRuntime>(
           entt::exclude<ParticleEmitterComponent>)) {
    orphans.push_back(entity);
  }
  for (entt::entity entity : orphans) {
    registry.remove<ParticleEmitterRuntime>(entity);
  }

  trails_.Update(delta_time);

  auto view = registry.view<ParticleEmitterComponent, TransformComponent>();
  if (view.begin() == view.end() && pool_.empty()) {
    return;
  }

  PhysicsCollisionQuery collision(scene);
  ParticleSimContext context = MakeContext(scene, collision);

  std::vector<entt::entity> finished;
  for (entt::entity entity : view) {
    SimulateEntity(scene, entity, delta_time, context);
    auto& runtime = registry.get<ParticleEmitterRuntime>(entity);
    const auto& effect = runtime.emitter->effect();
    if (effect &&
        effect->main.stop_action == ParticleStopAction::DestroyEntity &&
        runtime.emitter->IsFinished()) {
      finished.push_back(entity);
    }
  }
  for (entt::entity entity : finished) {
    scene.RemoveEntity(entity);
  }

  SimulatePool(delta_time, context);
}

void ParticleSystem::UpdatePreview(Scene& scene,
                                   std::span<const entt::entity> entities,
                                   float delta_time) {
  entt::registry& registry = scene.GetRegistry();

  std::vector<entt::entity> stale;
  for (entt::entity entity : registry.view<ParticleEmitterRuntime>()) {
    if (std::find(entities.begin(), entities.end(), entity) == entities.end()) {
      stale.push_back(entity);
    }
  }
  for (entt::entity entity : stale) {
    registry.remove<ParticleEmitterRuntime>(entity);
  }

  PhysicsCollisionQuery collision(scene);
  ParticleSimContext context = MakeContext(scene, collision);
  for (entt::entity entity : entities) {
    if (registry.valid(entity) &&
        registry.all_of<ParticleEmitterComponent, TransformComponent>(entity)) {
      SimulateEntity(scene, entity, delta_time, context);
    }
  }
}

ParticleEmitter* ParticleSystem::GetEmitter(Scene& scene, entt::entity entity) {
  entt::registry& registry = scene.GetRegistry();
  if (!registry.valid(entity)) {
    return nullptr;
  }
  auto* component = registry.try_get<ParticleEmitterComponent>(entity);
  if (!component) {
    return nullptr;
  }

  auto* runtime = registry.try_get<ParticleEmitterRuntime>(entity);
  if (!runtime) {
    runtime = &registry.emplace<ParticleEmitterRuntime>(entity);
    runtime->emitter = std::make_unique<ParticleEmitter>();
  }
  ParticleEmitter& emitter = *runtime->emitter;

  // Null while the asset is still loading, and again for a moment when it is
  // reloaded. The emitter remembers that it was playing across both.
  std::shared_ptr<ParticleEffectData> effect;
  if (component->effect.IsValid()) {
    effect = Engine::asset_manager().GetOrStartLoad<ParticleEffectData>(
        component->effect);
  }
  emitter.SetEffect(effect);

  if (auto* transform = registry.try_get<TransformComponent>(entity)) {
    emitter.SetTransform(transform->GetTransformMatrix());
  }
  emitter.SetRateScale(component->rate_scale);

  if (!runtime->started) {
    runtime->started = true;
    if (component->play_on_start) {
      emitter.Play();
    }
  }
  return &emitter;
}

void ParticleSystem::SimulateEntity(Scene& scene, entt::entity entity,
                                    float delta_time,
                                    const ParticleSimContext& context) {
  ParticleEmitter* emitter = GetEmitter(scene, entity);
  if (emitter) {
    emitter->Simulate(delta_time, context);
    drop_stats_ += emitter->TakeDropStats();
  }
}

ParticleEmitter* ParticleSystem::GetPooled(AssetHandle effect) {
  auto it = pool_.find(effect);
  if (it != pool_.end()) {
    return it->second.emitter.get();
  }
  // Loaded on the spot, so the first one-shot of an effect is not dropped.
  auto data = Engine::asset_manager().LoadAndGet<ParticleEffectData>(effect);
  if (!data) {
    return nullptr;
  }
  PooledEmitter pooled;
  pooled.emitter = std::make_unique<ParticleEmitter>();
  pooled.emitter->SetForceWorldSpace(true);
  pooled.emitter->SetEffect(data);
  ParticleEmitter* result = pooled.emitter.get();
  pool_.emplace(effect, std::move(pooled));
  return result;
}

void ParticleSystem::EmitAt(AssetHandle effect,
                            const ParticleEmitParams& params) {
  if (ParticleEmitter* emitter = GetPooled(effect)) {
    emitter->Emit(params);
  }
}

void ParticleSystem::PlayAt(AssetHandle effect, const glm::vec3& position,
                            const glm::vec3& direction) {
  if (ParticleEmitter* emitter = GetPooled(effect)) {
    emitter->PlayOnceAt(position, direction);
  }
}

void ParticleSystem::SimulatePool(float delta_time,
                                  const ParticleSimContext& context) {
  for (auto it = pool_.begin(); it != pool_.end();) {
    PooledEmitter& pooled = it->second;
    // Follow reloads of the asset.
    auto data = Engine::asset_manager().Get<ParticleEffectData>(it->first);
    if (data) {
      pooled.emitter->SetEffect(data);
    }
    pooled.emitter->Simulate(delta_time, context);
    drop_stats_ += pooled.emitter->TakeDropStats();

    if (pooled.emitter->IsAlive()) {
      pooled.idle_time = 0.0f;
    } else {
      pooled.idle_time += delta_time;
    }
    if (pooled.idle_time > kPoolIdleSeconds) {
      it = pool_.erase(it);
    } else {
      ++it;
    }
  }
}

const std::vector<ParticleMeshBatch*>& ParticleSystem::GetMeshBatches(
    Scene& scene, uint64_t frame) {
  if (mesh_frame_ != frame) {
    mesh_frame_ = frame;
    GatherMeshBatches(scene, frame);
  }
  return active_mesh_batches_;
}

void ParticleSystem::GatherMeshEmitter(const ParticleEmitter& emitter,
                                       const glm::vec4& tint) {
  // Sub-emitters run their own effects, so each is looked at on its own.
  for (const auto& sub : emitter.sub_emitters()) {
    if (sub) {
      GatherMeshEmitter(*sub, tint);
    }
  }
  const std::shared_ptr<ParticleEffectData>& effect = emitter.effect();
  if (!effect || effect->renderer.render_mode != ParticleRenderMode::Mesh ||
      !effect->renderer.mesh_model.IsValid() || emitter.particles().empty()) {
    return;
  }
  ParticleMeshBatch& batch = mesh_batches_[effect.get()];
  batch.effect = effect;
  batch.binding.model_handle = effect->renderer.mesh_model;
  batch.binding.mesh_index = effect->renderer.mesh_index;
  batch.binding.material_handle = effect->renderer.mesh_material;
  batch.binding.receive_shadows = effect->renderer.mesh_shadows;
  emitter.AppendMeshInstances(tint, batch.instances);
}

void ParticleSystem::GatherMeshBatches(Scene& scene, uint64_t frame) {
  active_mesh_batches_.clear();
  for (auto& [effect, batch] : mesh_batches_) {
    batch.instances.clear();
  }

  entt::registry& registry = scene.GetRegistry();
  for (entt::entity entity :
       registry.view<ParticleEmitterComponent, ParticleEmitterRuntime>()) {
    const auto& runtime = registry.get<ParticleEmitterRuntime>(entity);
    if (runtime.emitter) {
      GatherMeshEmitter(*runtime.emitter,
                        registry.get<ParticleEmitterComponent>(entity).tint);
    }
  }
  for (const auto& [handle, pooled] : pool_) {
    GatherMeshEmitter(*pooled.emitter, glm::vec4(1.0f));
  }

  for (auto it = mesh_batches_.begin(); it != mesh_batches_.end();) {
    ParticleMeshBatch& batch = it->second;
    if (!batch.instances.empty()) {
      batch.used_frame = frame;
      active_mesh_batches_.push_back(&batch);
      ++it;
    } else if (frame - batch.used_frame > kMeshBatchIdleFrames) {
      // Long unused, so no frame in flight still draws with its descriptors.
      it = mesh_batches_.erase(it);
    } else {
      ++it;
    }
  }
}

TrailHandle ParticleSystem::BeginTrail(AssetHandle effect, float width,
                                       const glm::vec4& tint) {
  // Loaded on the spot, like a one-shot, so the first trail has its
  // effect's settings.
  auto data = Engine::asset_manager().LoadAndGet<ParticleEffectData>(effect);
  TrailSettings settings;
  if (data) {
    const ParticleTrailModule& module = data->trails;
    settings.lifetime = module.lifetime.Evaluate(0.0f, 0.5f);
    settings.min_distance = module.min_vertex_distance;
    settings.max_points =
        static_cast<uint32_t>(std::max(module.max_points, 2));
  }
  return trails_.Begin(effect, settings, width, tint);
}

void ParticleSystem::Reset(Scene& scene) {
  scene.GetRegistry().clear<ParticleEmitterRuntime>();
  pool_.clear();
  trails_.ClearAll();
  drop_stats_ = {};
  // Bindings stay: frames in flight may still draw with their descriptors.
  mesh_frame_ = UINT64_MAX;
}

uint32_t ParticleSystem::GetPooledParticleCount() const {
  uint32_t count = 0;
  for (const auto& [handle, pooled] : pool_) {
    count += pooled.emitter->GetParticleCount(true);
  }
  return count;
}

}  // namespace wiesel
