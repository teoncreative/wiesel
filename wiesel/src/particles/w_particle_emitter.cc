//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "particles/w_particle_emitter.h"
#include "math/w_math.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

namespace wiesel {

namespace {

constexpr float kTwoPi = 6.28318530718f;
constexpr float kMinDuration = 0.0001f;
constexpr float kMinLifetime = 0.001f;
constexpr float kMinBurstInterval = 0.01f;
// Longest step simulated at once. A hitch should not fire a second's worth
// of particles through a wall.
constexpr float kMaxStep = 0.1f;
constexpr float kPrewarmStep = 1.0f / 30.0f;
constexpr int kMaxPrewarmSteps = 600;
constexpr uint32_t kMaxSubEmitterDepth = 3;
constexpr size_t kMaxOneShots = 256;
constexpr size_t kMaxEvents = 2048;
constexpr uint32_t kMinTrailPoints = 2;
constexpr uint32_t kMaxTrailPoints = 256;
// Slower contacts raise no collision event, so a particle resting on the
// ground does not fire its sub-emitter every frame.
constexpr float kMinEventImpactSpeed = 0.5f;
constexpr float kContactOffset = 0.001f;

// Salts for ParticleHash01, one per randomized property.
enum : uint32_t {
  kSaltSize = 1,
  kSaltColor,
  kSaltFrame,
  kSaltStartFrame,
  kSaltRow,
  kSaltRotation,
  kSaltForceX,
  kSaltForceY,
  kSaltForceZ,
  kSaltDrag,
  kSaltVelocityX,
  kSaltVelocityY,
  kSaltVelocityZ,
  kSaltRadial,
  kSaltSpeed,
  kSaltNoise,
  kSaltMeshAxisZ,
  kSaltMeshAxisAngle,
  kSaltLight,
};

uint32_t NewSeed() {
  static std::atomic<uint32_t> counter{0x2545F491u};
  uint32_t ticks = static_cast<uint32_t>(
      std::chrono::steady_clock::now().time_since_epoch().count());
  uint32_t seed = ticks ^ (counter.fetch_add(0x9E3779B9u) * 0x85EBCA6Bu);
  return seed != 0 ? seed : 1;
}

glm::vec3 SafeNormalize(const glm::vec3& v, const glm::vec3& fallback) {
  float len2 = glm::dot(v, v);
  if (len2 < 1e-12f) {
    return fallback;
  }
  return v / std::sqrt(len2);
}

// Rotation taking +Y onto `direction`.
glm::mat4 AlignYTo(const glm::vec3& direction) {
  const glm::vec3 up{0.0f, 1.0f, 0.0f};
  glm::vec3 dir = SafeNormalize(direction, up);
  float cos_angle = glm::clamp(glm::dot(up, dir), -1.0f, 1.0f);
  if (cos_angle > 0.9999f) {
    return glm::mat4(1.0f);
  }
  if (cos_angle < -0.9999f) {
    return glm::rotate(glm::mat4(1.0f), kTwoPi * 0.5f,
                       glm::vec3(1.0f, 0.0f, 0.0f));
  }
  glm::vec3 axis = glm::normalize(glm::cross(up, dir));
  return glm::rotate(glm::mat4(1.0f), std::acos(cos_angle), axis);
}

// A matrix's rotation with any scale divided out.
glm::mat3 RotationOf(const glm::mat4& m) {
  return glm::mat3(SafeNormalize(glm::vec3(m[0]), {1.0f, 0.0f, 0.0f}),
                   SafeNormalize(glm::vec3(m[1]), {0.0f, 1.0f, 0.0f}),
                   SafeNormalize(glm::vec3(m[2]), {0.0f, 0.0f, 1.0f}));
}

// Radius picked so points fill the band between the inner and outer edge
// evenly. `power` is 2 for a disc and 3 for a ball.
float BandRadius(float radius, float thickness, float random, float power) {
  float inner = 1.0f - glm::clamp(thickness, 0.0f, 1.0f);
  float lo = std::pow(inner, power);
  return radius * std::pow(lo + (1.0f - lo) * random, 1.0f / power);
}

uint32_t HashCell(int32_t x, int32_t y, int32_t z) {
  uint32_t h = static_cast<uint32_t>(x) * 0x8DA6B343u ^
               static_cast<uint32_t>(y) * 0xD8163841u ^
               static_cast<uint32_t>(z) * 0xCB1AB31Fu;
  h ^= h >> 13;
  h *= 0x5BD1E995u;
  h ^= h >> 15;
  return h;
}

float Gradient(uint32_t hash, float x, float y, float z) {
  uint32_t h = hash & 15u;
  float u = h < 8 ? x : y;
  float v = h < 4 ? y : ((h == 12 || h == 14) ? x : z);
  return ((h & 1u) != 0 ? -u : u) + ((h & 2u) != 0 ? -v : v);
}

float Fade(float t) {
  return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
}

// Gradient noise, roughly -1..1.
float Noise3(const glm::vec3& p) {
  glm::vec3 cell = glm::floor(p);
  int32_t xi = static_cast<int32_t>(cell.x);
  int32_t yi = static_cast<int32_t>(cell.y);
  int32_t zi = static_cast<int32_t>(cell.z);
  float x = p.x - cell.x;
  float y = p.y - cell.y;
  float z = p.z - cell.z;
  float u = Fade(x);
  float v = Fade(y);
  float w = Fade(z);

  float n000 = Gradient(HashCell(xi, yi, zi), x, y, z);
  float n100 = Gradient(HashCell(xi + 1, yi, zi), x - 1.0f, y, z);
  float n010 = Gradient(HashCell(xi, yi + 1, zi), x, y - 1.0f, z);
  float n110 = Gradient(HashCell(xi + 1, yi + 1, zi), x - 1.0f, y - 1.0f, z);
  float n001 = Gradient(HashCell(xi, yi, zi + 1), x, y, z - 1.0f);
  float n101 = Gradient(HashCell(xi + 1, yi, zi + 1), x - 1.0f, y, z - 1.0f);
  float n011 = Gradient(HashCell(xi, yi + 1, zi + 1), x, y - 1.0f, z - 1.0f);
  float n111 =
      Gradient(HashCell(xi + 1, yi + 1, zi + 1), x - 1.0f, y - 1.0f, z - 1.0f);

  float x00 = glm::mix(n000, n100, u);
  float x10 = glm::mix(n010, n110, u);
  float x01 = glm::mix(n001, n101, u);
  float x11 = glm::mix(n011, n111, u);
  return glm::mix(glm::mix(x00, x10, v), glm::mix(x01, x11, v), w);
}

// Three decorrelated noise channels as a direction field.
glm::vec3 NoiseVector(const glm::vec3& p) {
  return {Noise3(p), Noise3(p + glm::vec3(31.416f, -47.853f, 12.679f)),
          Noise3(p + glm::vec3(-113.5f, 71.3f, 19.7f))};
}

}  // namespace

void ParticleTrailStore::Reset(uint32_t max_points) {
  max_points_ = max_points;
  points_.clear();
  slots_.clear();
  free_.clear();
}

uint32_t ParticleTrailStore::Allocate(float lifetime) {
  uint32_t slot = 0;
  if (!free_.empty()) {
    slot = free_.back();
    free_.pop_back();
  } else {
    slot = static_cast<uint32_t>(slots_.size());
    slots_.emplace_back();
    points_.resize(points_.size() + max_points_);
  }
  slots_[slot] = Slot{0, 0, lifetime};
  return slot;
}

void ParticleTrailStore::Free(uint32_t slot) {
  slots_[slot].count = 0;
  free_.push_back(slot);
}

void ParticleTrailStore::Push(uint32_t slot, const glm::vec3& position,
                              float now) {
  Slot& s = slots_[slot];
  points_[slot * max_points_ + s.head] = {position, now};
  s.head = (s.head + 1) % max_points_;
  if (s.count < max_points_) {
    s.count++;
  }
}

void ParticleTrailStore::Expire(uint32_t slot, float now) {
  Slot& s = slots_[slot];
  // The oldest point may be past its lifetime as long as the one before it
  // is not: the renderer ends the ribbon partway between the two, so the
  // tail shortens smoothly instead of a point at a time.
  while (s.count > 1) {
    if (now - Point(slot, s.count - 2).birth_time <= s.lifetime) {
      break;
    }
    s.count--;
  }
  if (s.count == 1 && now - Point(slot, 0).birth_time > s.lifetime) {
    s.count = 0;
  }
}

const ParticleTrailPoint& ParticleTrailStore::Point(uint32_t slot,
                                                    uint32_t index) const {
  const Slot& s = slots_[slot];
  uint32_t i = (s.head + max_points_ - 1 - index) % max_points_;
  return points_[slot * max_points_ + i];
}

ParticleEmitter::ParticleEmitter() : random_(NewSeed()) {}

ParticleEmitter::~ParticleEmitter() = default;

void ParticleEmitter::SetEffect(std::shared_ptr<ParticleEffectData> effect) {
  if (effect_ == effect) {
    return;
  }
  bool was_playing = main_source_.active || play_pending_;
  effect_ = std::move(effect);
  particles_.clear();
  ghost_count_ = 0;
  events_.clear();
  sub_emitters_.clear();
  sub_trigger_mask_ = 0;
  one_shots_.clear();
  main_source_ = EmissionSource{};
  trail_points_ = 0;
  trails_.Reset(0);
  clock_ = 0.0f;
  play_pending_ = false;
  prewarm_pending_ = false;
  if (was_playing) {
    Play();
  }
}

void ParticleEmitter::Play() {
  if (!effect_) {
    play_pending_ = true;
    return;
  }
  if (paused_) {
    paused_ = false;
    if (main_source_.active) {
      return;
    }
  }
  if (main_source_.active) {
    return;
  }
  const ParticleMainModule& main = effect_->main;
  random_.Seed(main.random_seed != 0 ? main.random_seed : NewSeed());
  ResetSource(main_source_, main.looping);
  main_source_.delay = main.start_delay;
  has_played_ = true;
  prewarm_pending_ = main.looping && main.prewarm;
}

void ParticleEmitter::Pause() {
  paused_ = true;
}

void ParticleEmitter::Stop(bool clear) {
  main_source_.active = false;
  one_shots_.clear();
  paused_ = false;
  play_pending_ = false;
  prewarm_pending_ = false;
  if (clear) {
    Clear();
  }
}

void ParticleEmitter::Clear() {
  particles_.clear();
  ghost_count_ = 0;
  trails_.Reset(trail_points_);
  events_.clear();
  clock_ = 0.0f;
  for (auto& sub : sub_emitters_) {
    if (sub) {
      sub->Clear();
    }
  }
}

void ParticleEmitter::Restart() {
  Stop(true);
  Play();
}

bool ParticleEmitter::IsAlive() const {
  if (main_source_.active || play_pending_ || !one_shots_.empty() ||
      !particles_.empty()) {
    return true;
  }
  for (const auto& sub : sub_emitters_) {
    if (sub && sub->IsAlive()) {
      return true;
    }
  }
  return false;
}

bool ParticleEmitter::IsFinished() const {
  return has_played_ && !IsAlive();
}

bool ParticleEmitter::IsWorldSpace() const {
  return force_world_space_ ||
         (effect_ && effect_->main.simulation_space == ParticleSpace::World);
}

glm::mat4 ParticleEmitter::GetRenderMatrix() const {
  return IsWorldSpace() ? glm::mat4(1.0f) : world_;
}

ParticleDropStats ParticleEmitter::TakeDropStats() {
  ParticleDropStats stats = drop_stats_;
  drop_stats_ = {};
  for (const auto& sub : sub_emitters_) {
    if (sub) {
      stats += sub->TakeDropStats();
    }
  }
  return stats;
}

void ParticleEmitter::AppendMeshInstances(
    const glm::vec4& tint, std::vector<ParticleMeshInstance>& out) const {
  if (!effect_) {
    return;
  }
  const ParticleRendererModule& renderer = effect_->renderer;
  glm::mat4 to_world = GetRenderMatrix();
  glm::vec3 custom_axis = glm::length2(renderer.mesh_axis) > 1e-12f
                              ? glm::normalize(renderer.mesh_axis)
                              : glm::vec3(0.0f, 1.0f, 0.0f);

  out.reserve(out.size() + particles_.size());
  for (const Particle& particle : particles_) {
    if ((particle.flags & kParticleFlagGhost) != 0) {
      continue;
    }
    glm::vec3 axis = custom_axis;
    if (renderer.mesh_axis_mode == ParticleMeshAxis::Random) {
      // Uniform on the sphere, and the same for the particle's whole life.
      float z = ParticleHash01(particle.seed, kSaltMeshAxisZ) * 2.0f - 1.0f;
      float angle = ParticleHash01(particle.seed, kSaltMeshAxisAngle) *
                    glm::two_pi<float>();
      float radius = std::sqrt(glm::max(0.0f, 1.0f - z * z));
      axis = {radius * std::cos(angle), radius * std::sin(angle), z};
    }
    ParticleMeshInstance& instance = out.emplace_back();
    instance.transform =
        to_world * glm::translate(glm::mat4(1.0f), particle.position) *
        glm::mat4_cast(glm::angleAxis(particle.rotation, axis)) *
        glm::scale(glm::mat4(1.0f), glm::vec3(particle.size));
    instance.color = particle.color * tint;
  }
}

void ParticleEmitter::AppendLights(const glm::vec4& tint,
                                   std::vector<ParticleLight>& out) const {
  if (!effect_ || !effect_->lights.enabled) {
    return;
  }
  const ParticleLightModule& module = effect_->lights;
  const glm::mat4 to_world = GetRenderMatrix();
  int32_t left = module.max_lights;
  for (const Particle& particle : particles_) {
    if (left <= 0) {
      return;
    }
    if ((particle.flags & kParticleFlagGhost) != 0 ||
        ParticleHash01(particle.seed, kSaltLight) >= module.ratio) {
      continue;
    }
    const glm::vec4 color = particle.color * tint;
    const float range =
        module.range * (module.size_affects_range ? particle.size : 1.0f);
    const float intensity = module.intensity * color.a;
    if (range <= 0.0f || intensity <= 0.0f) {
      continue;
    }
    out.push_back({glm::vec3(to_world * glm::vec4(particle.position, 1.0f)),
                   glm::vec3(color), intensity, range});
    left--;
  }
}

uint32_t ParticleEmitter::GetParticleCount(bool include_sub_emitters) const {
  uint32_t count = static_cast<uint32_t>(particles_.size()) - ghost_count_;
  if (include_sub_emitters) {
    for (const auto& sub : sub_emitters_) {
      if (sub) {
        count += sub->GetParticleCount(true);
      }
    }
  }
  return count;
}

void ParticleEmitter::Emit(uint32_t count) {
  ParticleEmitParams params;
  params.count = count;
  Emit(params);
}

void ParticleEmitter::Emit(const ParticleEmitParams& params) {
  if (!effect_ || params.count == 0) {
    return;
  }
  SyncEffect();
  UpdateSpaceMatrices();

  SpawnRequest request;
  request.count = params.count;
  request.world = world_;
  if (params.direction) {
    glm::vec3 position = params.position.value_or(glm::vec3(world_[3]));
    request.world =
        glm::translate(glm::mat4(1.0f), position) * AlignYTo(*params.direction);
  } else if (params.position) {
    request.world[3] = glm::vec4(*params.position, 1.0f);
  }
  if (main_source_.active) {
    request.emitter_time =
        main_source_.time / glm::max(effect_->main.duration, kMinDuration);
  }
  request.velocity = params.velocity;
  request.size_scale = params.size_scale;
  request.speed_scale = params.speed_scale;
  request.lifetime_scale = params.lifetime_scale;
  request.color = params.color;
  Spawn(request);
}

void ParticleEmitter::PlayOnceAt(const glm::vec3& position,
                                 const glm::vec3& direction) {
  if (!effect_) {
    return;
  }
  if (one_shots_.size() >= kMaxOneShots) {
    drop_stats_.sequences++;
    return;
  }
  EmissionSource source;
  ResetSource(source, false);
  source.world =
      glm::translate(glm::mat4(1.0f), position) * AlignYTo(direction);
  source.delay = effect_->main.start_delay;
  one_shots_.push_back(std::move(source));
}

void ParticleEmitter::ResetSource(EmissionSource& source, bool looping) {
  source = EmissionSource{};
  source.active = true;
  source.looping = looping;
  source.world = world_;
  source.cycle_random = random_.Next01();
  const auto& bursts = effect_->emission.bursts;
  source.bursts.resize(bursts.size());
  for (size_t i = 0; i < bursts.size(); i++) {
    source.bursts[i].next = bursts[i].time;
  }
}

void ParticleEmitter::UpdateSpaceMatrices() {
  if (IsWorldSpace()) {
    to_world_ = glm::mat4(1.0f);
    to_sim_ = glm::mat4(1.0f);
  } else {
    to_world_ = world_;
    to_sim_ = glm::inverse(world_);
  }
}

void ParticleEmitter::SyncEffect() {
  const ParticleEffectData& fx = *effect_;

  uint32_t wanted_points = 0;
  if (fx.trails.enabled) {
    wanted_points = static_cast<uint32_t>(
        glm::clamp(fx.trails.max_points, static_cast<int32_t>(kMinTrailPoints),
                   static_cast<int32_t>(kMaxTrailPoints)));
  }
  if (wanted_points != trail_points_) {
    // Capacity is baked into the buffer layout, so existing trails go.
    for (size_t i = 0; i < particles_.size();) {
      if ((particles_[i].flags & kParticleFlagGhost) != 0) {
        particles_[i] = particles_.back();
        particles_.pop_back();
        continue;
      }
      particles_[i].trail = kParticleNoTrail;
      i++;
    }
    ghost_count_ = 0;
    trail_points_ = wanted_points;
    trails_.Reset(trail_points_);
  }

  while (particles_.size() > fx.main.max_particles) {
    RemoveParticle(particles_.size() - 1);
    drop_stats_.particles++;
  }
}

void ParticleEmitter::SyncSubEmitters(const ParticleSimContext& context) {
  const ParticleSubEmitterModule& module = effect_->sub_emitters;
  sub_trigger_mask_ = 0;
  size_t wanted = 0;
  if (module.enabled && context.resolve_effect &&
      depth_ < kMaxSubEmitterDepth) {
    wanted = module.emitters.size();
  }
  if (sub_emitters_.size() != wanted) {
    sub_emitters_.resize(wanted);
  }
  for (size_t i = 0; i < wanted; i++) {
    const ParticleSubEmitter& entry = module.emitters[i];
    std::shared_ptr<ParticleEffectData> fx;
    if (entry.effect.IsValid()) {
      fx = context.resolve_effect(entry.effect);
    }
    // An effect spawning itself; longer cycles end at the depth limit.
    if (fx == effect_) {
      fx = nullptr;
    }
    if (!fx) {
      sub_emitters_[i].reset();
      continue;
    }
    if (!sub_emitters_[i]) {
      sub_emitters_[i] = std::make_unique<ParticleEmitter>();
      sub_emitters_[i]->depth_ = depth_ + 1;
      sub_emitters_[i]->SetForceWorldSpace(true);
    }
    sub_emitters_[i]->SetEffect(fx);
    sub_trigger_mask_ |= 1u << static_cast<uint32_t>(entry.trigger);
  }
}

void ParticleEmitter::Simulate(float delta_time,
                               const ParticleSimContext& context) {
  if (!effect_) {
    return;
  }
  SyncEffect();
  SyncSubEmitters(context);
  if (paused_) {
    return;
  }

  if (prewarm_pending_) {
    prewarm_pending_ = false;
    float duration = glm::max(effect_->main.duration, kMinDuration);
    int steps = glm::clamp(static_cast<int>(std::ceil(duration / kPrewarmStep)),
                           1, kMaxPrewarmSteps);
    for (int i = 0; i < steps; i++) {
      Step(duration / static_cast<float>(steps), context);
    }
  }

  float dt = delta_time * glm::max(effect_->main.simulation_speed, 0.0f);
  dt = glm::min(dt, kMaxStep);
  if (dt <= 0.0f) {
    return;
  }
  Step(dt, context);
}

void ParticleEmitter::Step(float delta_time,
                           const ParticleSimContext& context) {
  UpdateSpaceMatrices();
  clock_ += delta_time;

  UpdateParticles(delta_time, context);

  if (main_source_.active) {
    main_source_.world = world_;
    UpdateSource(main_source_, delta_time);
  }
  for (EmissionSource& source : one_shots_) {
    UpdateSource(source, delta_time);
  }
  std::erase_if(one_shots_,
                [](const EmissionSource& source) { return !source.active; });

  DispatchEvents();
  for (auto& sub : sub_emitters_) {
    if (sub) {
      sub->Simulate(delta_time, context);
    }
  }
}

void ParticleEmitter::UpdateSource(EmissionSource& source, float delta_time) {
  const ParticleEffectData& fx = *effect_;
  float duration = glm::max(fx.main.duration, kMinDuration);

  glm::vec3 position = glm::vec3(source.world[3]);
  glm::vec3 prev_offset{0.0f};
  float moved = 0.0f;
  if (source.has_prev) {
    prev_offset = source.prev_position - position;
    moved = glm::length(prev_offset);
  }
  source.prev_position = position;
  source.has_prev = true;

  float step = delta_time;
  if (source.delay > 0.0f) {
    source.delay -= step;
    if (source.delay > 0.0f) {
      return;
    }
    step = -source.delay;
    source.delay = 0.0f;
  }

  if (fx.emission.enabled && moved > 0.0f && IsWorldSpace()) {
    float t = source.time / duration;
    float per_unit =
        fx.emission.rate_over_distance.Evaluate(t, source.cycle_random) *
        rate_scale_;
    if (per_unit > 0.0f) {
      source.distance_accum += moved * per_unit;
      uint32_t count = static_cast<uint32_t>(source.distance_accum);
      source.distance_accum -= static_cast<float>(count);
      if (count > 0) {
        SpawnRequest request;
        request.count = count;
        request.world = source.world;
        request.prev_offset = prev_offset;
        request.spread_time = delta_time;
        request.emitter_time = t;
        Spawn(request);
      }
    }
  }

  // A long step can cross the end of a cycle, more than once for very short
  // durations. The guard keeps a near-zero duration from spinning.
  for (int guard = 0; guard < 8 && step > 0.0f; guard++) {
    float end = glm::min(source.time + step, duration);
    EmitInterval(source, source.time, end, delta_time, prev_offset);
    step -= end - source.time;
    source.time = end;
    if (source.time < duration) {
      break;
    }
    if (!source.looping) {
      source.active = false;
      return;
    }
    source.time = 0.0f;
    source.cycle_random = random_.Next01();
    for (size_t i = 0; i < source.bursts.size(); i++) {
      source.bursts[i].done = 0;
      source.bursts[i].next =
          i < fx.emission.bursts.size() ? fx.emission.bursts[i].time : 0.0f;
    }
  }
}

void ParticleEmitter::EmitInterval(EmissionSource& source, float from, float to,
                                   float step_time,
                                   const glm::vec3& prev_offset) {
  const ParticleEmissionModule& emission = effect_->emission;
  if (!emission.enabled || to <= from) {
    return;
  }
  float duration = glm::max(effect_->main.duration, kMinDuration);
  float t = from / duration;

  float rate =
      emission.rate_over_time.Evaluate(t, source.cycle_random) * rate_scale_;
  if (rate > 0.0f) {
    source.rate_accum += rate * (to - from);
    uint32_t count = static_cast<uint32_t>(source.rate_accum);
    source.rate_accum -= static_cast<float>(count);
    if (count > 0) {
      SpawnRequest request;
      request.count = count;
      request.world = source.world;
      request.prev_offset = prev_offset;
      request.spread_time = step_time;
      request.emitter_time = t;
      Spawn(request);
    }
  }

  // Bursts added while playing get a state on first sight.
  while (source.bursts.size() < emission.bursts.size()) {
    BurstState state;
    state.next = emission.bursts[source.bursts.size()].time;
    source.bursts.push_back(state);
  }
  for (size_t i = 0; i < emission.bursts.size(); i++) {
    const ParticleBurst& burst = emission.bursts[i];
    BurstState& state = source.bursts[i];
    for (int guard = 0; guard < 64; guard++) {
      bool cycles_left = burst.cycles == 0 || state.done < burst.cycles;
      if (!cycles_left || state.next > to) {
        break;
      }
      if (random_.Next01() < burst.probability) {
        float wanted = burst.count.Evaluate(t, random_.Next01()) * rate_scale_;
        if (wanted >= 0.5f) {
          SpawnRequest request;
          request.count = static_cast<uint32_t>(std::lround(wanted));
          request.world = source.world;
          request.emitter_time = t;
          Spawn(request);
        }
      }
      state.done++;
      state.next += glm::max(burst.interval, kMinBurstInterval);
    }
  }
}

void ParticleEmitter::SampleShape(glm::vec3& out_position,
                                  glm::vec3& out_direction) {
  const ParticleShapeModule& shape = effect_->shape;
  const glm::vec3 up{0.0f, 1.0f, 0.0f};
  switch (shape.type) {
    case ParticleShapeType::Point: {
      out_position = glm::vec3(0.0f);
      out_direction = random_.UnitVector();
      break;
    }
    case ParticleShapeType::Sphere:
    case ParticleShapeType::Hemisphere: {
      glm::vec3 dir = random_.UnitVector();
      if (shape.type == ParticleShapeType::Hemisphere) {
        dir.y = std::abs(dir.y);
      }
      float r = BandRadius(shape.radius, shape.radius_thickness,
                           random_.Next01(), 3.0f);
      out_position = dir * r;
      out_direction = dir;
      break;
    }
    case ParticleShapeType::Cone: {
      float theta = random_.Next01() * glm::radians(shape.arc);
      float pick = random_.Next01();
      float r = BandRadius(shape.radius, shape.radius_thickness, pick, 2.0f);
      // Particles further out on the base lean further out, as if they all
      // came from the cone's tip. A zero radius has no base to read that
      // from, so the lean is picked directly.
      float lean = shape.radius > 1e-5f ? r / shape.radius : std::sqrt(pick);
      float tilt = glm::radians(shape.angle) * lean;
      float c = std::cos(theta);
      float s = std::sin(theta);
      out_position = {c * r, 0.0f, s * r};
      out_direction = {c * std::sin(tilt), std::cos(tilt), s * std::sin(tilt)};
      break;
    }
    case ParticleShapeType::Box: {
      out_position = {(random_.Next01() - 0.5f) * shape.box_size.x,
                      (random_.Next01() - 0.5f) * shape.box_size.y,
                      (random_.Next01() - 0.5f) * shape.box_size.z};
      out_direction = up;
      break;
    }
    case ParticleShapeType::Circle: {
      float theta = random_.Next01() * glm::radians(shape.arc);
      float r = BandRadius(shape.radius, shape.radius_thickness,
                           random_.Next01(), 2.0f);
      float c = std::cos(theta);
      float s = std::sin(theta);
      out_position = {c * r, 0.0f, s * r};
      out_direction = {c, 0.0f, s};
      break;
    }
    case ParticleShapeType::Edge: {
      out_position = {(random_.Next01() * 2.0f - 1.0f) * shape.radius, 0.0f,
                      0.0f};
      out_direction = up;
      break;
    }
  }
}

void ParticleEmitter::Spawn(const SpawnRequest& request) {
  const ParticleEffectData& fx = *effect_;
  size_t capacity = fx.main.max_particles;
  size_t room = capacity > particles_.size() ? capacity - particles_.size() : 0;
  uint32_t count =
      static_cast<uint32_t>(glm::min<size_t>(request.count, room));
  drop_stats_.particles += request.count - count;
  if (count == 0) {
    return;
  }

  bool world_space = IsWorldSpace();
  glm::mat4 spawn = world_space ? request.world : to_sim_ * request.world;
  glm::mat3 spawn_basis(spawn);
  glm::vec3 prev_offset = world_space ? request.prev_offset : glm::vec3(0.0f);
  glm::vec3 extra_velocity =
      world_space ? request.velocity : glm::mat3(to_sim_) * request.velocity;

  glm::mat4 shape_matrix(1.0f);
  if (fx.shape.enabled) {
    shape_matrix = glm::translate(glm::mat4(1.0f), fx.shape.position) *
                   glm::mat4_cast(math::EulerToQuat(fx.shape.rotation)) *
                   glm::scale(glm::mat4(1.0f), fx.shape.scale);
  }
  glm::mat3 shape_basis(shape_matrix);
  glm::vec3 origin = glm::vec3(spawn * shape_matrix[3]);

  const glm::vec3 up{0.0f, 1.0f, 0.0f};
  float t = request.emitter_time;
  particles_.reserve(particles_.size() + count);
  for (uint32_t i = 0; i < count; i++) {
    Particle particle;
    particle.seed = random_.NextU32();

    glm::vec3 local_position{0.0f};
    glm::vec3 local_direction = up;
    if (fx.shape.enabled) {
      glm::vec3 sampled{0.0f};
      SampleShape(sampled, local_direction);
      local_position = glm::vec3(shape_matrix * glm::vec4(sampled, 1.0f));
      local_direction = SafeNormalize(shape_basis * local_direction, up);
      if (fx.shape.spherize_direction > 0.0f) {
        glm::vec3 outward =
            SafeNormalize(shape_basis * sampled, local_direction);
        local_direction =
            glm::mix(local_direction, outward,
                     glm::clamp(fx.shape.spherize_direction, 0.0f, 1.0f));
      }
      if (fx.shape.randomize_direction > 0.0f) {
        local_direction =
            glm::mix(local_direction, random_.UnitVector(),
                     glm::clamp(fx.shape.randomize_direction, 0.0f, 1.0f));
      }
      local_direction = SafeNormalize(local_direction, up);
    }
    glm::vec3 direction =
        SafeNormalize(spawn_basis * local_direction, local_direction);

    // Where in the step this particle appears: 0 at its start, 1 at its end.
    float when = 1.0f;
    if (request.spread_time > 0.0f) {
      when = (static_cast<float>(i) + random_.Next01()) /
             static_cast<float>(count);
    }
    glm::vec3 offset = prev_offset * (1.0f - when);

    float speed =
        fx.main.start_speed.Evaluate(t, random_.Next01()) * request.speed_scale;
    particle.lifetime =
        glm::max(fx.main.start_lifetime.Evaluate(t, random_.Next01()) *
                     request.lifetime_scale,
                 kMinLifetime);
    particle.start_size =
        fx.main.start_size.Evaluate(t, random_.Next01()) * request.size_scale;
    particle.rotation =
        glm::radians(fx.main.start_rotation.Evaluate(t, random_.Next01()));
    particle.start_color =
        fx.main.start_color.Evaluate(t, random_.Next01()) * request.color;
    particle.origin = origin + offset;
    particle.position =
        glm::vec3(spawn * glm::vec4(local_position, 1.0f)) + offset;
    particle.velocity = direction * speed + extra_velocity;
    particle.total_velocity = particle.velocity;

    // Catch up on the part of the step the particle already lived through.
    particle.age = (1.0f - when) * request.spread_time;
    if (particle.age >= particle.lifetime) {
      continue;
    }
    particle.position += particle.velocity * particle.age;
    ApplyLifetimeVisuals(particle, particle.age / particle.lifetime);

    if (trail_points_ > 0 && random_.Next01() < fx.trails.ratio) {
      float trail_life =
          glm::max(fx.trails.lifetime.Evaluate(t, random_.Next01()), 0.01f);
      particle.trail = trails_.Allocate(trail_life);
      trails_.Push(particle.trail, particle.position, clock_);
    }

    particles_.push_back(particle);
    if (HasSubEmitter(ParticleSubEmitterTrigger::Birth)) {
      QueueEvent(ParticleSubEmitterTrigger::Birth, particle, particle.position,
                 glm::vec3(0.0f));
    }
  }
}

void ParticleEmitter::ApplyLifetimeVisuals(Particle& particle, float t) const {
  const ParticleEffectData& fx = *effect_;

  particle.size = particle.start_size;
  if (fx.size_over_lifetime.enabled) {
    particle.size *= fx.size_over_lifetime.size.Evaluate(
        t, ParticleHash01(particle.seed, kSaltSize));
  }

  particle.color = particle.start_color;
  if (fx.color_over_lifetime.enabled) {
    particle.color *= fx.color_over_lifetime.color.Evaluate(
        t, ParticleHash01(particle.seed, kSaltColor));
  }

  particle.frame = 0.0f;
  const ParticleTextureSheetModule& sheet = fx.texture_sheet;
  if (sheet.enabled) {
    int32_t tiles_x = glm::max(sheet.tiles_x, 1);
    int32_t tiles_y = glm::max(sheet.tiles_y, 1);
    int32_t frames = sheet.single_row ? tiles_x : tiles_x * tiles_y;
    float progress = sheet.frame_over_time.Evaluate(
                         t, ParticleHash01(particle.seed, kSaltFrame)) *
                     sheet.cycles;
    float start = sheet.start_frame.Evaluate(
        0.0f, ParticleHash01(particle.seed, kSaltStartFrame));
    float frame = progress * static_cast<float>(frames) + start;
    frame -= std::floor(frame / static_cast<float>(frames)) *
             static_cast<float>(frames);
    int32_t index = glm::clamp(static_cast<int32_t>(frame), 0, frames - 1);
    if (sheet.single_row) {
      int32_t row = sheet.row;
      if (sheet.random_row) {
        row = static_cast<int32_t>(ParticleHash01(particle.seed, kSaltRow) *
                                   static_cast<float>(tiles_y));
      }
      index += glm::clamp(row, 0, tiles_y - 1) * tiles_x;
    }
    particle.frame = static_cast<float>(index);
  }
}

glm::vec3 ParticleEmitter::ModuleVectorToSim(
    const glm::vec3& value, ParticleSpace space,
    const glm::mat3& emitter_rotation) const {
  bool world_space = IsWorldSpace();
  if (space == ParticleSpace::Local) {
    return world_space ? emitter_rotation * value : value;
  }
  return world_space ? value : glm::mat3(to_sim_) * value;
}

void ParticleEmitter::UpdateParticles(float delta_time,
                                      const ParticleSimContext& context) {
  const ParticleEffectData& fx = *effect_;
  bool world_space = IsWorldSpace();
  glm::mat3 emitter_rotation = RotationOf(world_);

  glm::vec3 gravity = context.gravity * fx.main.gravity_modifier;
  if (!world_space) {
    gravity = glm::mat3(to_sim_) * gravity;
  }

  int32_t octaves = glm::clamp(fx.noise.octaves, 1, 4);
  glm::vec3 noise_scroll{0.0f, clock_ * fx.noise.scroll_speed, 0.0f};

  for (size_t i = 0; i < particles_.size();) {
    Particle& particle = particles_[i];

    if ((particle.flags & kParticleFlagGhost) != 0) {
      trails_.Expire(particle.trail, clock_);
      if (trails_.Count(particle.trail) == 0) {
        RemoveParticle(i);
        continue;
      }
      i++;
      continue;
    }

    particle.age += delta_time;
    if (particle.age >= particle.lifetime) {
      if (!KillParticle(i)) {
        i++;
      }
      continue;
    }
    float t = particle.age / particle.lifetime;
    uint32_t seed = particle.seed;

    glm::vec3 acceleration = gravity;
    if (fx.force.enabled) {
      glm::vec3 force{
          fx.force.x.Evaluate(t, ParticleHash01(seed, kSaltForceX)),
          fx.force.y.Evaluate(t, ParticleHash01(seed, kSaltForceY)),
          fx.force.z.Evaluate(t, ParticleHash01(seed, kSaltForceZ))};
      acceleration +=
          ModuleVectorToSim(force, fx.force.space, emitter_rotation);
    }
    particle.velocity += acceleration * delta_time;

    if (fx.drag.enabled) {
      float drag = fx.drag.drag.Evaluate(t, ParticleHash01(seed, kSaltDrag));
      if (fx.drag.multiply_by_size) {
        drag *= particle.size;
      }
      if (drag > 0.0f) {
        particle.velocity /= 1.0f + drag * delta_time;
      }
      if (fx.drag.speed_limit > 0.0f) {
        float speed = glm::length(particle.velocity);
        if (speed > fx.drag.speed_limit) {
          float keep = std::pow(
              1.0f - glm::clamp(fx.drag.limit_dampen, 0.0f, 1.0f), delta_time);
          float limited =
              fx.drag.speed_limit + (speed - fx.drag.speed_limit) * keep;
          particle.velocity *= limited / speed;
        }
      }
    }

    glm::vec3 velocity = particle.velocity;
    if (fx.velocity.enabled) {
      glm::vec3 linear{
          fx.velocity.x.Evaluate(t, ParticleHash01(seed, kSaltVelocityX)),
          fx.velocity.y.Evaluate(t, ParticleHash01(seed, kSaltVelocityY)),
          fx.velocity.z.Evaluate(t, ParticleHash01(seed, kSaltVelocityZ))};
      velocity +=
          ModuleVectorToSim(linear, fx.velocity.space, emitter_rotation);
      float radial =
          fx.velocity.radial.Evaluate(t, ParticleHash01(seed, kSaltRadial));
      if (radial != 0.0f) {
        glm::vec3 outward = particle.position - particle.origin;
        float distance = glm::length(outward);
        if (distance > 1e-5f) {
          velocity += outward * (radial / distance);
        }
      }
      velocity *= fx.velocity.speed_multiplier.Evaluate(
          t, ParticleHash01(seed, kSaltSpeed));
    }

    if (fx.noise.enabled) {
      float strength =
          fx.noise.strength.Evaluate(t, ParticleHash01(seed, kSaltNoise));
      if (strength != 0.0f) {
        glm::vec3 sample =
            particle.position * fx.noise.frequency + noise_scroll;
        glm::vec3 turbulence{0.0f};
        float amplitude = 1.0f;
        for (int32_t octave = 0; octave < octaves; octave++) {
          turbulence += NoiseVector(sample) * amplitude;
          sample *= fx.noise.octave_scale;
          amplitude *= fx.noise.octave_multiplier;
        }
        velocity += turbulence * strength;
      }
    }

    glm::vec3 target = particle.position + velocity * delta_time;
    if (fx.collision.enabled) {
      target = Collide(particle, target, context);
      if (particle.age >= particle.lifetime) {
        particle.position = target;
        if (!KillParticle(i)) {
          i++;
        }
        continue;
      }
    }
    particle.position = target;
    particle.total_velocity = velocity;

    if (fx.rotation_over_lifetime.enabled) {
      particle.rotation +=
          glm::radians(fx.rotation_over_lifetime.angular_velocity.Evaluate(
              t, ParticleHash01(seed, kSaltRotation))) *
          delta_time;
    }
    ApplyLifetimeVisuals(particle, t);

    if (particle.trail != kParticleNoTrail) {
      trails_.Expire(particle.trail, clock_);
      bool push = trails_.Count(particle.trail) == 0;
      if (!push) {
        float gap = glm::distance(trails_.Point(particle.trail, 0).position,
                                  particle.position);
        push = gap >= glm::max(fx.trails.min_vertex_distance, 0.001f);
      }
      if (push) {
        trails_.Push(particle.trail, particle.position, clock_);
      }
    }

    i++;
  }
}

glm::vec3 ParticleEmitter::Collide(Particle& particle, const glm::vec3& target,
                                   const ParticleSimContext& context) {
  const ParticleCollisionModule& collision = effect_->collision;
  float radius = glm::max(particle.size * 0.5f * collision.radius_scale, 0.0f);

  glm::vec3 from = glm::vec3(to_world_ * glm::vec4(particle.position, 1.0f));
  glm::vec3 to = glm::vec3(to_world_ * glm::vec4(target, 1.0f));
  glm::vec3 move = to - from;
  float distance = glm::length(move);
  if (distance < 1e-6f) {
    return target;
  }
  glm::vec3 direction = move / distance;

  // Where the particle's center is at the moment of contact, and the
  // surface normal there, both in world space.
  glm::vec3 contact{0.0f};
  glm::vec3 normal{0.0f, 1.0f, 0.0f};
  bool hit = false;
  if (collision.mode == ParticleCollisionMode::Plane) {
    float floor_y = collision.plane_height + radius;
    if (to.y < floor_y && move.y < 0.0f && from.y >= collision.plane_height) {
      float along =
          from.y > floor_y ? (from.y - floor_y) / (from.y - to.y) : 0.0f;
      contact = from + move * along;
      contact.y = floor_y;
      hit = true;
    }
  } else if (context.collision) {
    glm::vec3 surface{0.0f};
    if (context.collision->Raycast(from, to + direction * radius,
                                   collision.collision_mask, surface, normal)) {
      normal = SafeNormalize(normal, -direction);
      if (glm::dot(normal, direction) > 0.0f) {
        normal = -normal;
      }
      contact = surface + normal * radius;
      hit = true;
    }
  }
  if (!hit) {
    return target;
  }

  bool world_space = IsWorldSpace();
  glm::vec3 sim_normal = normal;
  if (!world_space) {
    sim_normal =
        SafeNormalize(glm::transpose(glm::mat3(to_world_)) * normal, normal);
  }

  float approach = glm::dot(particle.velocity, sim_normal);
  if (approach < 0.0f) {
    particle.velocity -= (1.0f + collision.bounce) * approach * sim_normal;
  }
  particle.velocity *= 1.0f - glm::clamp(collision.dampen, 0.0f, 1.0f);

  if (collision.lifetime_loss > 0.0f) {
    particle.age += collision.lifetime_loss * particle.lifetime;
  }
  if (collision.min_kill_speed > 0.0f &&
      glm::length(particle.velocity) < collision.min_kill_speed) {
    particle.age = particle.lifetime;
  }

  glm::vec3 resting = contact + normal * kContactOffset;
  glm::vec3 result =
      world_space ? resting : glm::vec3(to_sim_ * glm::vec4(resting, 1.0f));
  if (-approach > kMinEventImpactSpeed &&
      HasSubEmitter(ParticleSubEmitterTrigger::Collision)) {
    QueueEvent(ParticleSubEmitterTrigger::Collision, particle, result, normal);
  }
  return result;
}

bool ParticleEmitter::KillParticle(size_t index) {
  Particle& particle = particles_[index];
  if (HasSubEmitter(ParticleSubEmitterTrigger::Death)) {
    QueueEvent(ParticleSubEmitterTrigger::Death, particle, particle.position,
               glm::vec3(0.0f));
  }
  if (particle.trail != kParticleNoTrail &&
      !effect_->trails.die_with_particle) {
    trails_.Push(particle.trail, particle.position, clock_);
    particle.flags |= kParticleFlagGhost;
    ghost_count_++;
    return false;
  }
  RemoveParticle(index);
  return true;
}

void ParticleEmitter::RemoveParticle(size_t index) {
  Particle& particle = particles_[index];
  if (particle.trail != kParticleNoTrail) {
    trails_.Free(particle.trail);
  }
  if ((particle.flags & kParticleFlagGhost) != 0) {
    ghost_count_--;
  }
  particles_[index] = particles_.back();
  particles_.pop_back();
}

void ParticleEmitter::QueueEvent(ParticleSubEmitterTrigger trigger,
                                 const Particle& particle,
                                 const glm::vec3& position,
                                 const glm::vec3& normal) {
  if (events_.size() >= kMaxEvents) {
    drop_stats_.events++;
    return;
  }
  Event event;
  event.trigger = trigger;
  event.position = glm::vec3(to_world_ * glm::vec4(position, 1.0f));
  event.velocity = glm::mat3(to_world_) * particle.total_velocity;
  event.normal = normal;
  event.color = particle.color;
  events_.push_back(event);
}

void ParticleEmitter::DispatchEvents() {
  if (events_.empty()) {
    return;
  }
  const auto& entries = effect_->sub_emitters.emitters;
  size_t count = glm::min(entries.size(), sub_emitters_.size());
  for (const Event& event : events_) {
    for (size_t i = 0; i < count; i++) {
      const ParticleSubEmitter& entry = entries[i];
      if (entry.trigger != event.trigger || !sub_emitters_[i]) {
        continue;
      }
      if (entry.probability < 1.0f && random_.Next01() >= entry.probability) {
        continue;
      }
      ParticleEmitParams params;
      params.count = entry.count;
      params.position = event.position;
      if (glm::dot(event.normal, event.normal) > 0.0f) {
        params.direction = event.normal;
      }
      params.velocity = event.velocity * entry.inherit_velocity;
      if (entry.inherit_color) {
        params.color = event.color;
      }
      sub_emitters_[i]->Emit(params);
    }
  }
  events_.clear();
}

}  // namespace wiesel
