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

#include <functional>
#include <glm/glm.hpp>
#include <memory>
#include <optional>
#include <span>
#include <vector>

#include "particles/w_particle_effect.h"
#include "particles/w_particle_random.h"
#include "particles/w_particle_stats.h"

namespace wiesel {

inline constexpr uint32_t kParticleNoTrail = UINT32_MAX;

// Dead, kept only until its trail has faded.
inline constexpr uint32_t kParticleFlagGhost = 1u << 0;

// One live particle. Positions and velocities are in simulation space: the
// emitter's local space or world space, see ParticleEmitter::IsWorldSpace.
struct Particle {
  glm::vec3 position{0.0f};
  float age = 0.0f;
  // Integrated by gravity, forces, drag and bounces.
  glm::vec3 velocity{0.0f};
  float lifetime = 1.0f;
  // velocity plus the velocity and noise modules. What the particle actually
  // moved by last step.
  glm::vec3 total_velocity{0.0f};
  float start_size = 1.0f;
  glm::vec3 origin{0.0f};
  float size = 1.0f;
  glm::vec4 start_color{1.0f};
  glm::vec4 color{1.0f};
  float rotation = 0.0f;  // radians
  float frame = 0.0f;     // texture sheet tile index
  uint32_t seed = 0;
  uint32_t trail = kParticleNoTrail;
  uint32_t flags = 0;
};

struct ParticleTrailPoint {
  glm::vec3 position{0.0f};
  float birth_time = 0.0f;  // emitter clock
};

// Fixed-capacity ring of points per trail, all trails in one flat buffer.
class ParticleTrailStore {
 public:
  // Drops every trail and sets the per-trail capacity.
  void Reset(uint32_t max_points);

  uint32_t Allocate(float lifetime);
  void Free(uint32_t slot);
  void Push(uint32_t slot, const glm::vec3& position, float now);
  // Drops points older than the trail's lifetime.
  void Expire(uint32_t slot, float now);

  uint32_t Count(uint32_t slot) const { return slots_[slot].count; }

  float Lifetime(uint32_t slot) const { return slots_[slot].lifetime; }

  // index 0 is the newest point.
  const ParticleTrailPoint& Point(uint32_t slot, uint32_t index) const;

  uint32_t max_points() const { return max_points_; }

 private:
  struct Slot {
    uint32_t head = 0;  // next write position
    uint32_t count = 0;
    float lifetime = 0.0f;
  };

  uint32_t max_points_ = 0;
  std::vector<ParticleTrailPoint> points_;
  std::vector<Slot> slots_;
  std::vector<uint32_t> free_;
};

// One particle of a mesh mode effect, as the mesh passes draw it.
struct ParticleMeshInstance {
  glm::mat4 transform{1.0f};  // mesh to world
  glm::vec4 color{1.0f};
};

// A particle that shines, see ParticleLightModule.
struct ParticleLight {
  glm::vec3 position{0.0f};  // world
  glm::vec3 color{1.0f};
  float intensity = 1.0f;
  float range = 1.0f;
};

// Overrides for an explicit Emit call. Unset fields fall back to the effect.
struct ParticleEmitParams {
  uint32_t count = 1;
  // World position of the shape's origin.
  std::optional<glm::vec3> position;
  // World direction the shape's +Y axis points along.
  std::optional<glm::vec3> direction;
  // World velocity added to every emitted particle.
  glm::vec3 velocity{0.0f};
  float size_scale = 1.0f;
  float speed_scale = 1.0f;
  float lifetime_scale = 1.0f;
  glm::vec4 color{1.0f};
};

// World queries for the collision module. Keeps the simulation free of the
// physics engine, so it runs in tests and tools without one.
class ParticleCollisionQuery {
 public:
  virtual ~ParticleCollisionQuery() = default;

  virtual bool Raycast(const glm::vec3& from, const glm::vec3& to,
                       uint16_t collision_mask, glm::vec3& out_point,
                       glm::vec3& out_normal) const = 0;
};

struct ParticleSimContext {
  glm::vec3 gravity{0.0f, -9.81f, 0.0f};
  // Null disables World collisions.
  const ParticleCollisionQuery* collision = nullptr;
  // Looks up a sub-emitter's effect. Empty disables sub-emitters.
  std::function<std::shared_ptr<ParticleEffectData>(AssetHandle)>
      resolve_effect;
};

// Simulates one effect: a flat particle buffer plus the emission state that
// feeds it. Owns no GPU state.
class ParticleEmitter {
 public:
  ParticleEmitter();
  ~ParticleEmitter();

  ParticleEmitter(const ParticleEmitter&) = delete;
  ParticleEmitter& operator=(const ParticleEmitter&) = delete;

  // Swapping the effect drops all particles.
  void SetEffect(std::shared_ptr<ParticleEffectData> effect);

  const std::shared_ptr<ParticleEffectData>& effect() const { return effect_; }

  // Simulate in world space whatever the effect says. For emitters that have
  // no transform of their own: pooled one-shots and sub-emitters.
  void SetForceWorldSpace(bool force) { force_world_space_ = force; }

  void SetTransform(const glm::mat4& world) { world_ = world; }

  const glm::mat4& transform() const { return world_; }

  // Multiplies emission rates and burst counts.
  void SetRateScale(float scale) { rate_scale_ = scale; }

  // Starts the effect's own emission, or resumes it when paused.
  void Play();
  void Pause();
  // Stops emitting. Live particles finish their life unless `clear` is set.
  void Stop(bool clear = false);
  // Removes every particle, sub-emitters included.
  void Clear();
  void Restart();

  bool IsEmitting() const { return main_source_.active && !paused_; }

  bool IsPaused() const { return paused_; }

  // True while there is anything left to simulate or draw.
  bool IsAlive() const;
  // True once a played effect has nothing left. Never true while looping.
  bool IsFinished() const;

  // Emits right now through the shape, regardless of playback state.
  void Emit(uint32_t count);
  void Emit(const ParticleEmitParams& params);

  // Runs the effect's emission for one cycle at a world position, with the
  // shape's +Y along `direction`. Any number can run at once; they all feed
  // this emitter's buffer.
  void PlayOnceAt(const glm::vec3& position, const glm::vec3& direction);

  void Simulate(float delta_time, const ParticleSimContext& context);

  std::span<const Particle> particles() const { return particles_; }

  const ParticleTrailStore& trails() const { return trails_; }

  bool IsWorldSpace() const;

  // Simulation space to world.
  glm::mat4 GetRenderMatrix() const;

  // Seconds simulated since the last Clear. Trail points are stamped with it.
  float clock() const { return clock_; }

  const std::vector<std::unique_ptr<ParticleEmitter>>& sub_emitters() const {
    return sub_emitters_;
  }

  // Visible particles, trail ghosts excluded.
  uint32_t GetParticleCount(bool include_sub_emitters = true) const;

  // Drops since the last call, sub-emitters included. Clears the counters.
  ParticleDropStats TakeDropStats();

  // Appends this emitter's particles as mesh instances, each tinted by
  // `tint`. Sub-emitters are not included: they run their own effects.
  void AppendMeshInstances(const glm::vec4& tint,
                           std::vector<ParticleMeshInstance>& out) const;
  // Appends the particles that shine, in the same way.
  void AppendLights(const glm::vec4& tint,
                    std::vector<ParticleLight>& out) const;

 private:
  struct BurstState {
    int32_t done = 0;
    float next = 0.0f;
  };

  // One run of the emission module. The emitter's own playback is one; every
  // PlayOnceAt adds another.
  struct EmissionSource {
    glm::mat4 world{1.0f};
    glm::vec3 prev_position{0.0f};
    bool has_prev = false;
    bool looping = false;
    bool active = false;
    float delay = 0.0f;
    float time = 0.0f;
    float rate_accum = 0.0f;
    float distance_accum = 0.0f;
    float cycle_random = 0.0f;
    std::vector<BurstState> bursts;
  };

  struct SpawnRequest {
    uint32_t count = 0;
    // Emitter space to world.
    glm::mat4 world{1.0f};
    // World offset back to where the source was a step ago.
    glm::vec3 prev_offset{0.0f};
    // Spread spawn times over this much of the step. 0 spawns all at once.
    float spread_time = 0.0f;
    // Normalized emitter time for start values.
    float emitter_time = 0.0f;
    glm::vec3 velocity{0.0f};
    float size_scale = 1.0f;
    float speed_scale = 1.0f;
    float lifetime_scale = 1.0f;
    glm::vec4 color{1.0f};
  };

  struct Event {
    ParticleSubEmitterTrigger trigger = ParticleSubEmitterTrigger::Birth;
    glm::vec3 position{0.0f};  // world
    glm::vec3 velocity{0.0f};  // world
    glm::vec3 normal{0.0f};    // world, zero when there is none
    glm::vec4 color{1.0f};
  };

  void ResetSource(EmissionSource& source, bool looping);
  void UpdateSpaceMatrices();
  void SyncEffect();
  void SyncSubEmitters(const ParticleSimContext& context);
  void Step(float delta_time, const ParticleSimContext& context);
  void UpdateSource(EmissionSource& source, float delta_time);
  void EmitInterval(EmissionSource& source, float from, float to,
                    float step_time, const glm::vec3& prev_offset);
  void Spawn(const SpawnRequest& request);
  void SampleShape(glm::vec3& out_position, glm::vec3& out_direction);
  void UpdateParticles(float delta_time, const ParticleSimContext& context);
  void ApplyLifetimeVisuals(Particle& particle, float t) const;
  glm::vec3 ModuleVectorToSim(const glm::vec3& value, ParticleSpace space,
                              const glm::mat3& emitter_rotation) const;
  // Moves towards `target`, bouncing off whatever is in the way. Returns the
  // position the particle ends up at.
  glm::vec3 Collide(Particle& particle, const glm::vec3& target,
                    const ParticleSimContext& context);
  // Returns false when the particle stays behind as a trail ghost.
  bool KillParticle(size_t index);
  void RemoveParticle(size_t index);
  void QueueEvent(ParticleSubEmitterTrigger trigger, const Particle& particle,
                  const glm::vec3& position, const glm::vec3& normal);
  void DispatchEvents();

  bool HasSubEmitter(ParticleSubEmitterTrigger trigger) const {
    return (sub_trigger_mask_ & (1u << static_cast<uint32_t>(trigger))) != 0;
  }

  std::shared_ptr<ParticleEffectData> effect_;
  // Trail capacity the store was last sized for. 0 while trails are off.
  uint32_t trail_points_ = 0;
  bool force_world_space_ = false;
  uint32_t depth_ = 0;

  glm::mat4 world_{1.0f};
  glm::mat4 to_world_{1.0f};
  glm::mat4 to_sim_{1.0f};
  float rate_scale_ = 1.0f;

  bool paused_ = false;
  bool has_played_ = false;
  // Play was asked for before an effect was set.
  bool play_pending_ = false;
  bool prewarm_pending_ = false;
  float clock_ = 0.0f;

  EmissionSource main_source_;
  std::vector<EmissionSource> one_shots_;

  ParticleRandom random_;
  std::vector<Particle> particles_;
  uint32_t ghost_count_ = 0;
  ParticleTrailStore trails_;

  std::vector<Event> events_;

  ParticleDropStats drop_stats_;
  // Parallel to the effect's sub-emitter list. Null where an entry has no
  // usable effect.
  std::vector<std::unique_ptr<ParticleEmitter>> sub_emitters_;
  uint32_t sub_trigger_mask_ = 0;
};

}  // namespace wiesel
