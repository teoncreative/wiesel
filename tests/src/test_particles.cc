//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

//
// The particle simulation, driven directly. ParticleEmitter owns no GPU state
// and reaches physics and assets only through ParticleSimContext, so every
// module can be pinned here without a renderer, a physics world or an asset
// manager.
//

#include <glm/gtc/matrix_transform.hpp>
#include <nlohmann/json.hpp>

#include "particles/w_particle_component.h"
#include "particles/w_particle_emitter.h"
#include "particles/w_particle_serializer.h"
#include "rendering/features/w_particle_feature.h"
#include "scene/w_component_registry.h"
#include "scene/w_entity.h"
#include "scene/w_scene.h"
#include "systems/w_particle_system.h"
#include "w_test.h"
#include "w_test_scene.h"

using namespace wiesel;
using namespace wiesel::test;

namespace {

// A quiet baseline: nothing emits and nothing moves until a test says so.
std::shared_ptr<ParticleEffectData> MakeEffect() {
  auto effect = std::make_shared<ParticleEffectData>();
  effect->main.duration = 1.0f;
  effect->main.looping = false;
  effect->main.random_seed = 1234;
  effect->main.start_lifetime = ParticleValue::Constant(10.0f);
  effect->main.start_speed = ParticleValue::Constant(0.0f);
  effect->main.start_size = ParticleValue::Constant(1.0f);
  effect->emission.rate_over_time = ParticleValue::Constant(0.0f);
  effect->shape.type = ParticleShapeType::Edge;
  effect->shape.radius = 0.0f;
  return effect;
}

void Run(ParticleEmitter& emitter, float seconds,
         const ParticleSimContext& context = {}) {
  int steps = static_cast<int>(std::lround(seconds / kStep));
  for (int i = 0; i < steps; i++) {
    emitter.Simulate(kStep, context);
  }
}

}  // namespace

WIESEL_TEST(ParticleCurveInterpolates) {
  ParticleCurve linear({{0.0f, 0.0f}, {1.0f, 2.0f}},
                       ParticleCurveInterp::Linear);
  EXPECT_NEAR(linear.Evaluate(0.0f), 0.0f, 1e-4f);
  EXPECT_NEAR(linear.Evaluate(0.5f), 1.0f, 1e-3f);
  EXPECT_NEAR(linear.Evaluate(1.0f), 2.0f, 1e-4f);
  // Out of range clamps instead of extrapolating.
  EXPECT_NEAR(linear.Evaluate(4.0f), 2.0f, 1e-4f);

  ParticleCurve step({{0.0f, 1.0f}, {0.5f, 3.0f}}, ParticleCurveInterp::Step);
  EXPECT_NEAR(step.EvaluateExact(0.25f), 1.0f, 1e-4f);
  EXPECT_NEAR(step.EvaluateExact(0.75f), 3.0f, 1e-4f);

  // Keys arrive unsorted from an editor drag and still have to work.
  ParticleCurve unsorted({{1.0f, 5.0f}, {0.0f, 1.0f}},
                         ParticleCurveInterp::Linear);
  EXPECT_NEAR(unsorted.Evaluate(0.0f), 1.0f, 1e-4f);
  EXPECT_NEAR(unsorted.Evaluate(1.0f), 5.0f, 1e-4f);
}

WIESEL_TEST(ParticleSmoothCurvePassesThroughKeys) {
  ParticleCurve curve({{0.0f, 0.0f}, {0.3f, 1.0f}, {1.0f, 0.25f}},
                      ParticleCurveInterp::Smooth);
  EXPECT_NEAR(curve.EvaluateExact(0.0f), 0.0f, 1e-4f);
  EXPECT_NEAR(curve.EvaluateExact(0.3f), 1.0f, 1e-4f);
  EXPECT_NEAR(curve.EvaluateExact(1.0f), 0.25f, 1e-4f);
  // The baked table follows the exact curve closely.
  EXPECT_NEAR(curve.Evaluate(0.6f), curve.EvaluateExact(0.6f), 0.01f);
}

WIESEL_TEST(ParticleGradientBlends) {
  ParticleGradient gradient(glm::vec4(1.0f, 0.0f, 0.0f, 1.0f),
                            glm::vec4(0.0f, 0.0f, 1.0f, 0.0f));
  glm::vec4 mid = gradient.Evaluate(0.5f);
  EXPECT_NEAR(mid.r, 0.5f, 0.01f);
  EXPECT_NEAR(mid.b, 0.5f, 0.01f);
  EXPECT_NEAR(mid.a, 0.5f, 0.01f);
}

WIESEL_TEST(ParticleRateEmitsOverTime) {
  auto effect = MakeEffect();
  effect->main.duration = 5.0f;
  effect->emission.rate_over_time = ParticleValue::Constant(30.0f);

  ParticleEmitter emitter;
  emitter.SetEffect(effect);
  emitter.Play();
  Run(emitter, 1.0f);
  EXPECT_NEAR(emitter.GetParticleCount(), 30.0, 1.0);
  Run(emitter, 1.0f);
  EXPECT_NEAR(emitter.GetParticleCount(), 60.0, 1.0);
}

WIESEL_TEST(ParticleRateScaleMultipliesEmission) {
  auto effect = MakeEffect();
  effect->main.duration = 5.0f;
  effect->emission.rate_over_time = ParticleValue::Constant(30.0f);

  ParticleEmitter emitter;
  emitter.SetEffect(effect);
  emitter.SetRateScale(0.5f);
  emitter.Play();
  Run(emitter, 1.0f);
  EXPECT_NEAR(emitter.GetParticleCount(), 15.0, 1.0);
}

WIESEL_TEST(ParticleBurstFiresOnceAndRepeats) {
  auto effect = MakeEffect();
  ParticleBurst burst;
  burst.time = 0.0f;
  burst.count = ParticleValue::Constant(20.0f);
  burst.cycles = 3;
  burst.interval = 0.25f;
  effect->emission.bursts.push_back(burst);

  ParticleEmitter emitter;
  emitter.SetEffect(effect);
  emitter.Play();
  emitter.Simulate(kStep, {});
  EXPECT_TRUE(emitter.GetParticleCount() == 20);
  Run(emitter, 0.2f);
  EXPECT_TRUE(emitter.GetParticleCount() == 20);
  Run(emitter, 0.9f);
  EXPECT_TRUE(emitter.GetParticleCount() == 60);
}

WIESEL_TEST(ParticlesDieAfterTheirLifetime) {
  auto effect = MakeEffect();
  effect->main.start_lifetime = ParticleValue::Constant(0.5f);
  ParticleBurst burst;
  burst.count = ParticleValue::Constant(10.0f);
  effect->emission.bursts.push_back(burst);

  ParticleEmitter emitter;
  emitter.SetEffect(effect);
  emitter.Play();
  Run(emitter, 0.4f);
  EXPECT_TRUE(emitter.GetParticleCount() == 10);
  EXPECT_TRUE(!emitter.IsFinished());
  Run(emitter, 0.2f);
  EXPECT_TRUE(emitter.GetParticleCount() == 0);
  // Emission runs for the full duration even with nothing left alive.
  EXPECT_TRUE(!emitter.IsFinished());
  Run(emitter, 0.6f);
  EXPECT_TRUE(emitter.IsFinished());
}

WIESEL_TEST(ParticleLoopingEffectNeverFinishes) {
  auto effect = MakeEffect();
  effect->main.looping = true;
  effect->main.start_lifetime = ParticleValue::Constant(0.2f);
  ParticleBurst burst;
  burst.count = ParticleValue::Constant(4.0f);
  effect->emission.bursts.push_back(burst);

  ParticleEmitter emitter;
  emitter.SetEffect(effect);
  emitter.Play();
  Run(emitter, 3.5f);
  EXPECT_TRUE(emitter.IsEmitting());
  EXPECT_TRUE(!emitter.IsFinished());
  emitter.Stop();
  EXPECT_TRUE(!emitter.IsEmitting());
  Run(emitter, 0.5f);
  EXPECT_TRUE(emitter.IsFinished());
}

WIESEL_TEST(ParticleCountIsCapped) {
  auto effect = MakeEffect();
  effect->main.max_particles = 25;
  ParticleBurst burst;
  burst.count = ParticleValue::Constant(100.0f);
  effect->emission.bursts.push_back(burst);

  ParticleEmitter emitter;
  emitter.SetEffect(effect);
  emitter.Play();
  emitter.Simulate(kStep, {});
  EXPECT_TRUE(emitter.GetParticleCount() == 25);

  // Lowering the cap on a running effect trims what is already there.
  effect->main.max_particles = 5;
  emitter.Simulate(kStep, {});
  EXPECT_TRUE(emitter.GetParticleCount() == 5);
}

WIESEL_TEST(ParticleStartDelayHoldsEmission) {
  auto effect = MakeEffect();
  effect->main.start_delay = 0.5f;
  ParticleBurst burst;
  burst.count = ParticleValue::Constant(8.0f);
  effect->emission.bursts.push_back(burst);

  ParticleEmitter emitter;
  emitter.SetEffect(effect);
  emitter.Play();
  Run(emitter, 0.4f);
  EXPECT_TRUE(emitter.GetParticleCount() == 0);
  Run(emitter, 0.2f);
  EXPECT_TRUE(emitter.GetParticleCount() == 8);
}

WIESEL_TEST(ParticlePauseFreezesEverything) {
  auto effect = MakeEffect();
  effect->main.start_speed = ParticleValue::Constant(2.0f);
  ParticleEmitter emitter;
  emitter.SetEffect(effect);
  emitter.Emit(1);
  Run(emitter, 0.5f);
  float before = emitter.particles()[0].position.y;
  emitter.Pause();
  Run(emitter, 0.5f);
  EXPECT_NEAR(emitter.particles()[0].position.y, before, 1e-5f);
  emitter.Play();
  Run(emitter, 0.5f);
  EXPECT_GT(emitter.particles()[0].position.y, before + 0.5f);
}

WIESEL_TEST(ParticleSpeedMovesAlongShapeAxis) {
  auto effect = MakeEffect();
  effect->main.start_speed = ParticleValue::Constant(2.0f);

  ParticleEmitter emitter;
  emitter.SetEffect(effect);
  emitter.Emit(1);
  Run(emitter, 1.0f);
  // Shapes emit along +Y.
  const Particle& particle = emitter.particles()[0];
  EXPECT_NEAR(particle.position.x, 0.0f, 1e-3f);
  EXPECT_NEAR(particle.position.y, 2.0f, 0.02f);
  EXPECT_NEAR(particle.position.z, 0.0f, 1e-3f);
}

WIESEL_TEST(ParticleGravityAccelerates) {
  auto effect = MakeEffect();
  effect->main.gravity_modifier = 1.0f;

  ParticleEmitter emitter;
  emitter.SetEffect(effect);
  emitter.Emit(1);
  ParticleSimContext context;
  context.gravity = {0.0f, -10.0f, 0.0f};
  Run(emitter, 1.0f, context);
  const Particle& particle = emitter.particles()[0];
  EXPECT_NEAR(particle.velocity.y, -10.0f, 0.05f);
  EXPECT_NEAR(particle.position.y, -5.0f, 0.15f);
}

WIESEL_TEST(ParticleLocalSpaceFollowsEmitter) {
  auto effect = MakeEffect();
  effect->main.simulation_space = ParticleSpace::Local;

  ParticleEmitter emitter;
  emitter.SetEffect(effect);
  emitter.Emit(1);
  emitter.SetTransform(
      glm::translate(glm::mat4(1.0f), glm::vec3(5.0f, 0.0f, 0.0f)));
  Run(emitter, 0.1f);

  // The particle never moved in its own space; drawing it moves it.
  EXPECT_NEAR(emitter.particles()[0].position.x, 0.0f, 1e-4f);
  glm::vec3 drawn = glm::vec3(emitter.GetRenderMatrix() *
                              glm::vec4(emitter.particles()[0].position, 1.0f));
  EXPECT_NEAR(drawn.x, 5.0f, 1e-4f);
}

WIESEL_TEST(ParticleWorldSpaceStaysBehind) {
  auto effect = MakeEffect();
  effect->main.simulation_space = ParticleSpace::World;

  ParticleEmitter emitter;
  emitter.SetEffect(effect);
  emitter.SetTransform(
      glm::translate(glm::mat4(1.0f), glm::vec3(1.0f, 2.0f, 3.0f)));
  emitter.Emit(1);
  emitter.SetTransform(
      glm::translate(glm::mat4(1.0f), glm::vec3(9.0f, 2.0f, 3.0f)));
  Run(emitter, 0.1f);

  glm::vec3 drawn = glm::vec3(emitter.GetRenderMatrix() *
                              glm::vec4(emitter.particles()[0].position, 1.0f));
  EXPECT_NEAR(drawn.x, 1.0f, 1e-4f);
  EXPECT_NEAR(drawn.y, 2.0f, 1e-4f);
}

WIESEL_TEST(ParticleRateOverDistanceNeedsMovement) {
  auto effect = MakeEffect();
  effect->main.duration = 10.0f;
  effect->main.simulation_space = ParticleSpace::World;
  effect->emission.rate_over_distance = ParticleValue::Constant(4.0f);

  ParticleEmitter emitter;
  emitter.SetEffect(effect);
  emitter.Play();
  Run(emitter, 0.5f);
  EXPECT_TRUE(emitter.GetParticleCount() == 0);

  // Five units in a straight line, four particles per unit.
  for (int i = 1; i <= 50; i++) {
    emitter.SetTransform(glm::translate(
        glm::mat4(1.0f), glm::vec3(0.1f * static_cast<float>(i), 0.0f, 0.0f)));
    emitter.Simulate(kStep, {});
  }
  EXPECT_NEAR(emitter.GetParticleCount(), 20.0, 1.0);
  // They are spread along the path, not bunched at the frame ends.
  float min_x = 100.0f;
  float max_x = -100.0f;
  for (const Particle& particle : emitter.particles()) {
    min_x = glm::min(min_x, particle.position.x);
    max_x = glm::max(max_x, particle.position.x);
  }
  EXPECT_LT(min_x, 0.5f);
  EXPECT_GT(max_x, 4.5f);
}

WIESEL_TEST(ParticleEmitParamsPlaceAndAim) {
  auto effect = MakeEffect();
  effect->main.simulation_space = ParticleSpace::World;
  effect->main.start_speed = ParticleValue::Constant(3.0f);

  ParticleEmitter emitter;
  emitter.SetEffect(effect);
  ParticleEmitParams params;
  params.count = 4;
  params.position = glm::vec3(10.0f, 0.0f, 0.0f);
  params.direction = glm::vec3(1.0f, 0.0f, 0.0f);
  params.size_scale = 2.0f;
  emitter.Emit(params);
  EXPECT_TRUE(emitter.GetParticleCount() == 4);
  Run(emitter, 1.0f);
  for (const Particle& particle : emitter.particles()) {
    EXPECT_NEAR(particle.position.x, 13.0f, 0.05f);
    EXPECT_NEAR(particle.position.y, 0.0f, 1e-3f);
    EXPECT_NEAR(particle.size, 2.0f, 1e-4f);
  }
}

WIESEL_TEST(ParticlePlayOnceRunsOneCycle) {
  auto effect = MakeEffect();
  // A looping effect still plays a single cycle as a one-shot.
  effect->main.looping = true;
  effect->main.duration = 0.5f;
  effect->main.start_lifetime = ParticleValue::Constant(0.25f);
  ParticleBurst burst;
  burst.count = ParticleValue::Constant(6.0f);
  effect->emission.bursts.push_back(burst);

  ParticleEmitter emitter;
  emitter.SetForceWorldSpace(true);
  emitter.SetEffect(effect);
  emitter.PlayOnceAt({0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
  emitter.PlayOnceAt({20.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
  emitter.Simulate(kStep, {});
  EXPECT_TRUE(emitter.GetParticleCount() == 12);
  int far_side = 0;
  for (const Particle& particle : emitter.particles()) {
    if (particle.position.x > 10.0f) {
      far_side++;
    }
  }
  EXPECT_TRUE(far_side == 6);
  Run(emitter, 1.0f);
  EXPECT_TRUE(emitter.GetParticleCount() == 0);
  EXPECT_TRUE(!emitter.IsAlive());
}

WIESEL_TEST(ParticleSizeAndColorFollowLifetime) {
  auto effect = MakeEffect();
  effect->main.start_lifetime = ParticleValue::Constant(1.0f);
  effect->main.start_size = ParticleValue::Constant(2.0f);
  effect->size_over_lifetime.enabled = true;
  effect->size_over_lifetime.size = ParticleValue::Curve(1.0f, 0.0f);
  effect->color_over_lifetime.enabled = true;
  effect->color_over_lifetime.color = ParticleColor::Gradient(
      glm::vec4(1.0f), glm::vec4(1.0f, 1.0f, 1.0f, 0.0f));

  ParticleEmitter emitter;
  emitter.SetEffect(effect);
  emitter.Emit(1);
  EXPECT_NEAR(emitter.particles()[0].size, 2.0f, 0.01f);
  Run(emitter, 0.5f);
  EXPECT_NEAR(emitter.particles()[0].size, 1.0f, 0.1f);
  EXPECT_NEAR(emitter.particles()[0].color.a, 0.5f, 0.05f);
}

WIESEL_TEST(ParticleDragSlowsDown) {
  auto effect = MakeEffect();
  effect->main.start_speed = ParticleValue::Constant(10.0f);
  effect->drag.enabled = true;
  effect->drag.drag = ParticleValue::Constant(2.0f);

  ParticleEmitter emitter;
  emitter.SetEffect(effect);
  emitter.Emit(1);
  Run(emitter, 1.0f);
  float speed = glm::length(emitter.particles()[0].velocity);
  EXPECT_LT(speed, 2.0f);
  EXPECT_GT(speed, 0.5f);
}

WIESEL_TEST(ParticleForceAndVelocityModules) {
  auto effect = MakeEffect();
  effect->force.enabled = true;
  effect->force.x = ParticleValue::Constant(2.0f);
  effect->velocity.enabled = true;
  effect->velocity.z = ParticleValue::Constant(3.0f);

  ParticleEmitter emitter;
  emitter.SetEffect(effect);
  emitter.Emit(1);
  Run(emitter, 1.0f);
  const Particle& particle = emitter.particles()[0];
  // The force builds up speed; the velocity module is a constant offset that
  // is never folded into the particle's own velocity.
  EXPECT_NEAR(particle.velocity.x, 2.0f, 0.05f);
  EXPECT_NEAR(particle.velocity.z, 0.0f, 1e-4f);
  EXPECT_NEAR(particle.position.z, 3.0f, 0.05f);
  EXPECT_NEAR(particle.total_velocity.z, 3.0f, 1e-3f);
}

WIESEL_TEST(ParticleNoisePerturbsPath) {
  auto effect = MakeEffect();
  effect->noise.enabled = true;
  effect->noise.strength = ParticleValue::Constant(2.0f);
  effect->noise.frequency = 1.3f;

  ParticleEmitter emitter;
  emitter.SetEffect(effect);
  ParticleEmitParams params;
  params.position = glm::vec3(0.37f, 1.91f, -2.4f);
  emitter.SetForceWorldSpace(true);
  emitter.Emit(params);
  glm::vec3 start = emitter.particles()[0].position;
  Run(emitter, 1.0f);
  EXPECT_GT(glm::distance(start, emitter.particles()[0].position), 0.05f);
}

WIESEL_TEST(ParticlePlaneCollisionBounces) {
  auto effect = MakeEffect();
  effect->main.simulation_space = ParticleSpace::World;
  effect->main.gravity_modifier = 1.0f;
  effect->main.start_size = ParticleValue::Constant(0.2f);
  effect->collision.enabled = true;
  effect->collision.mode = ParticleCollisionMode::Plane;
  effect->collision.plane_height = 0.0f;
  effect->collision.bounce = 0.5f;
  effect->collision.dampen = 0.0f;
  effect->collision.radius_scale = 1.0f;

  ParticleEmitter emitter;
  emitter.SetEffect(effect);
  emitter.SetTransform(
      glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 2.0f, 0.0f)));
  emitter.Emit(1);

  ParticleSimContext context;
  context.gravity = {0.0f, -10.0f, 0.0f};
  float lowest = 100.0f;
  bool went_up_again = false;
  float previous_y = 2.0f;
  bool has_hit = false;
  for (int i = 0; i < 180; i++) {
    emitter.Simulate(kStep, context);
    float y = emitter.particles()[0].position.y;
    lowest = glm::min(lowest, y);
    if (y < 0.2f) {
      has_hit = true;
    }
    if (has_hit && y > previous_y + 1e-4f) {
      went_up_again = true;
    }
    previous_y = y;
  }
  // Never below the plane by more than its radius allows.
  EXPECT_GT(lowest, 0.09f);
  EXPECT_TRUE(went_up_again);
}

WIESEL_TEST(ParticleCollisionCanKill) {
  auto effect = MakeEffect();
  effect->main.simulation_space = ParticleSpace::World;
  effect->main.gravity_modifier = 1.0f;
  effect->collision.enabled = true;
  effect->collision.mode = ParticleCollisionMode::Plane;
  effect->collision.lifetime_loss = 1.0f;

  ParticleEmitter emitter;
  emitter.SetEffect(effect);
  emitter.SetTransform(
      glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 1.0f, 0.0f)));
  emitter.Emit(3);
  ParticleSimContext context;
  context.gravity = {0.0f, -10.0f, 0.0f};
  Run(emitter, 2.0f, context);
  EXPECT_TRUE(emitter.GetParticleCount() == 0);
}

namespace {

// A wall at x = 5 facing back towards the origin.
class WallQuery : public ParticleCollisionQuery {
 public:
  bool Raycast(const glm::vec3& from, const glm::vec3& to,
               uint16_t collision_mask, glm::vec3& out_point,
               glm::vec3& out_normal) const override {
    last_mask = collision_mask;
    if (from.x < 5.0f && to.x >= 5.0f) {
      float along = (5.0f - from.x) / (to.x - from.x);
      out_point = from + (to - from) * along;
      out_normal = {-1.0f, 0.0f, 0.0f};
      return true;
    }
    return false;
  }

  mutable uint16_t last_mask = 0;
};

}  // namespace

WIESEL_TEST(ParticleWorldCollisionUsesQuery) {
  auto effect = MakeEffect();
  effect->main.simulation_space = ParticleSpace::World;
  effect->main.start_speed = ParticleValue::Constant(10.0f);
  effect->shape.rotation = {0.0f, 0.0f, -90.0f};  // +Y onto +X
  effect->collision.enabled = true;
  effect->collision.mode = ParticleCollisionMode::World;
  effect->collision.bounce = 1.0f;
  effect->collision.dampen = 0.0f;
  effect->collision.collision_mask = 0x0005;

  ParticleEmitter emitter;
  emitter.SetEffect(effect);
  emitter.Emit(1);

  WallQuery wall;
  ParticleSimContext context;
  context.collision = &wall;
  Run(emitter, 1.0f, context);
  const Particle& particle = emitter.particles()[0];
  EXPECT_LT(particle.position.x, 5.0f);
  EXPECT_LT(particle.velocity.x, -9.0f);
  EXPECT_TRUE(wall.last_mask == 0x0005);
}

WIESEL_TEST(ParticleSubEmitterFiresOnDeath) {
  auto child = MakeEffect();
  child->main.start_lifetime = ParticleValue::Constant(5.0f);
  AssetHandle child_handle = AssetHandle::Generate();

  auto parent = MakeEffect();
  parent->main.simulation_space = ParticleSpace::World;
  parent->main.start_lifetime = ParticleValue::Constant(0.25f);
  parent->sub_emitters.enabled = true;
  ParticleSubEmitter sub;
  sub.trigger = ParticleSubEmitterTrigger::Death;
  sub.effect = child_handle;
  sub.count = 3;
  parent->sub_emitters.emitters.push_back(sub);

  ParticleSimContext context;
  context.resolve_effect = [&](AssetHandle handle) {
    return handle == child_handle ? child : nullptr;
  };

  ParticleEmitter emitter;
  emitter.SetEffect(parent);
  emitter.SetTransform(
      glm::translate(glm::mat4(1.0f), glm::vec3(4.0f, 0.0f, 0.0f)));
  emitter.Simulate(kStep, context);
  emitter.Emit(2);
  Run(emitter, 0.2f, context);
  EXPECT_TRUE(emitter.GetParticleCount(false) == 2);
  EXPECT_TRUE(emitter.GetParticleCount(true) == 2);
  Run(emitter, 0.2f, context);
  EXPECT_TRUE(emitter.GetParticleCount(false) == 0);
  EXPECT_TRUE(emitter.GetParticleCount(true) == 6);
  // The children appear where their parents died, and keep the effect alive.
  EXPECT_TRUE(emitter.sub_emitters().size() == 1);
  EXPECT_NEAR(emitter.sub_emitters()[0]->particles()[0].position.x, 4.0f,
              0.01f);
  EXPECT_TRUE(emitter.IsAlive());
}

WIESEL_TEST(ParticleSubEmitterCannotRecurseForever) {
  AssetHandle handle = AssetHandle::Generate();
  auto effect = MakeEffect();
  effect->main.start_lifetime = ParticleValue::Constant(0.05f);
  effect->sub_emitters.enabled = true;
  ParticleSubEmitter sub;
  sub.trigger = ParticleSubEmitterTrigger::Death;
  sub.effect = handle;
  sub.count = 2;
  effect->sub_emitters.emitters.push_back(sub);

  // Same settings under a second pointer, so the cycle is not a direct self
  // reference and only the depth limit can stop it.
  auto twin = std::make_shared<ParticleEffectData>(*effect);
  ParticleSimContext context;
  context.resolve_effect = [&](AssetHandle) {
    return twin;
  };

  ParticleEmitter emitter;
  emitter.SetEffect(effect);
  emitter.Simulate(kStep, context);
  emitter.Emit(1);
  Run(emitter, 2.0f, context);
  EXPECT_TRUE(emitter.GetParticleCount(true) == 0);
  EXPECT_TRUE(!emitter.IsAlive());
}

WIESEL_TEST(ParticleTrailsOutliveTheirParticle) {
  auto effect = MakeEffect();
  effect->main.simulation_space = ParticleSpace::World;
  effect->main.start_lifetime = ParticleValue::Constant(0.5f);
  effect->main.start_speed = ParticleValue::Constant(4.0f);
  effect->trails.enabled = true;
  effect->trails.lifetime = ParticleValue::Constant(0.3f);
  effect->trails.min_vertex_distance = 0.1f;
  effect->trails.die_with_particle = false;

  ParticleEmitter emitter;
  emitter.SetEffect(effect);
  emitter.Emit(1);
  Run(emitter, 0.4f);
  const Particle& particle = emitter.particles()[0];
  EXPECT_TRUE(particle.trail != kParticleNoTrail);
  uint32_t points = emitter.trails().Count(particle.trail);
  EXPECT_GT(points, 3.0);
  // Newest first, and no point older than the trail may be except the last.
  EXPECT_GT(emitter.trails().Point(particle.trail, 0).position.y,
            emitter.trails().Point(particle.trail, points - 1).position.y);

  Run(emitter, 0.2f);
  // Dead, but the ribbon is still fading.
  EXPECT_TRUE(emitter.GetParticleCount() == 0);
  EXPECT_TRUE(emitter.particles().size() == 1);
  EXPECT_TRUE(emitter.IsAlive());
  Run(emitter, 0.5f);
  EXPECT_TRUE(emitter.particles().empty());
  EXPECT_TRUE(!emitter.IsAlive());
}

WIESEL_TEST(ParticleTrailsCanDieWithParticle) {
  auto effect = MakeEffect();
  effect->main.start_lifetime = ParticleValue::Constant(0.2f);
  effect->main.start_speed = ParticleValue::Constant(4.0f);
  effect->trails.enabled = true;
  effect->trails.die_with_particle = true;

  ParticleEmitter emitter;
  emitter.SetEffect(effect);
  emitter.Emit(5);
  Run(emitter, 0.3f);
  EXPECT_TRUE(emitter.particles().empty());

  // Turning trails off mid-flight must not leave particles pointing at
  // slots that no longer exist.
  emitter.Emit(5);
  Run(emitter, 0.05f);
  effect->trails.enabled = false;
  Run(emitter, 0.05f);
  for (const Particle& particle : emitter.particles()) {
    EXPECT_TRUE(particle.trail == kParticleNoTrail);
  }
}

WIESEL_TEST(ParticleTextureSheetAdvancesFrames) {
  auto effect = MakeEffect();
  effect->main.start_lifetime = ParticleValue::Constant(1.0f);
  effect->texture_sheet.enabled = true;
  effect->texture_sheet.tiles_x = 4;
  effect->texture_sheet.tiles_y = 2;

  ParticleEmitter emitter;
  emitter.SetEffect(effect);
  emitter.Emit(1);
  EXPECT_NEAR(emitter.particles()[0].frame, 0.0f, 1e-4f);
  Run(emitter, 0.5f);
  EXPECT_NEAR(emitter.particles()[0].frame, 4.0f, 1.0f);
  Run(emitter, 0.45f);
  EXPECT_NEAR(emitter.particles()[0].frame, 7.0f, 1e-4f);
}

WIESEL_TEST(ParticleSeedReplaysTheSameEffect) {
  auto effect = MakeEffect();
  effect->main.duration = 5.0f;
  effect->main.start_speed = ParticleValue::Range(1.0f, 5.0f);
  effect->emission.rate_over_time = ParticleValue::Constant(40.0f);
  effect->shape.type = ParticleShapeType::Sphere;
  effect->shape.radius = 1.0f;

  ParticleEmitter a;
  ParticleEmitter b;
  a.SetEffect(effect);
  b.SetEffect(effect);
  a.Play();
  b.Play();
  Run(a, 1.0f);
  Run(b, 1.0f);
  EXPECT_TRUE(a.particles().size() == b.particles().size());
  EXPECT_TRUE(!a.particles().empty());
  for (size_t i = 0; i < a.particles().size(); i++) {
    EXPECT_NEAR(
        glm::distance(a.particles()[i].position, b.particles()[i].position),
        0.0f, 1e-5f);
  }
}

WIESEL_TEST(ParticleShapesStayInsideTheirBounds) {
  auto effect = MakeEffect();
  effect->shape.radius = 2.0f;
  effect->shape.radius_thickness = 1.0f;

  ParticleEmitter emitter;
  emitter.SetEffect(effect);

  effect->shape.type = ParticleShapeType::Sphere;
  emitter.Emit(200);
  for (const Particle& particle : emitter.particles()) {
    EXPECT_LT(glm::length(particle.position), 2.001f);
  }
  emitter.Clear();

  effect->shape.type = ParticleShapeType::Hemisphere;
  emitter.Emit(200);
  for (const Particle& particle : emitter.particles()) {
    EXPECT_GT(particle.position.y, -1e-4f);
  }
  emitter.Clear();

  // A shell: thickness 0 puts everything on the surface.
  effect->shape.type = ParticleShapeType::Circle;
  effect->shape.radius_thickness = 0.0f;
  emitter.Emit(200);
  for (const Particle& particle : emitter.particles()) {
    EXPECT_NEAR(glm::length(particle.position), 2.0f, 1e-3f);
    EXPECT_NEAR(particle.position.y, 0.0f, 1e-5f);
  }
  emitter.Clear();

  effect->shape.type = ParticleShapeType::Box;
  effect->shape.box_size = {2.0f, 4.0f, 6.0f};
  emitter.Emit(200);
  for (const Particle& particle : emitter.particles()) {
    EXPECT_LT(std::abs(particle.position.x), 1.001f);
    EXPECT_LT(std::abs(particle.position.y), 2.001f);
    EXPECT_LT(std::abs(particle.position.z), 3.001f);
  }
}

// Spawns past max_particles are refused, and the refusal is counted so a
// too-small budget shows up instead of passing silently.
WIESEL_TEST(ParticleDropsAtTheBudgetAreCounted) {
  auto effect = MakeEffect();
  effect->main.max_particles = 5;
  ParticleEmitter emitter;
  emitter.SetEffect(effect);

  emitter.Emit(3);
  EXPECT_TRUE(emitter.TakeDropStats().particles == 0);

  emitter.Emit(10);
  EXPECT_TRUE(emitter.GetParticleCount() == 5);
  EXPECT_TRUE(emitter.TakeDropStats().particles == 8);
  // Taking clears, so totals are kept by whoever asks.
  EXPECT_TRUE(emitter.TakeDropStats().particles == 0);

  emitter.Emit(2);
  EXPECT_TRUE(emitter.TakeDropStats().particles == 2);
}

WIESEL_TEST(ParticleSequencesPastTheLimitAreCounted) {
  auto effect = MakeEffect();
  effect->main.duration = 5.0f;
  ParticleEmitter emitter;
  emitter.SetEffect(effect);

  for (int i = 0; i < 300; i++) {
    emitter.PlayOnceAt({0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
  }
  ParticleDropStats stats = emitter.TakeDropStats();
  EXPECT_TRUE(stats.sequences == 44);
  EXPECT_TRUE(stats.particles == 0);
}

// One-shots live in pooled emitters that come and go, so the scene's system
// is what keeps the running total.
WIESEL_TEST(ParticleSystemKeepsDropTotals) {
  Scene scene;
  ParticleSystem particles;
  Entity entity = scene.CreateEntity("fx");
  auto effect = MakeEffect();
  effect->main.max_particles = 4;
  entity.AddComponent<ParticleEmitterComponent>().play_on_start = false;

  ParticleEmitter* emitter = particles.GetEmitter(scene, entity.handle());
  EXPECT_TRUE(emitter != nullptr);
  if (!emitter) {
    return;
  }
  // The component names no asset, so the effect is handed over directly. It
  // only has to last until the system collects what was dropped.
  emitter->SetEffect(effect);
  emitter->Emit(10);
  entt::entity entities[] = {entity.handle()};
  particles.UpdatePreview(scene, entities, kStep);
  EXPECT_TRUE(particles.GetDropStats().particles == 6);

  particles.UpdatePreview(scene, entities, kStep);
  EXPECT_TRUE(particles.GetDropStats().particles == 6);

  particles.ResetDropStats();
  EXPECT_TRUE(particles.GetDropStats().particles == 0);
}

// Mesh particles reach the mesh passes as one transform and color each.
WIESEL_TEST(ParticleMeshInstancesCarryPositionSizeAndColor) {
  auto effect = MakeEffect();
  effect->main.start_size = ParticleValue::Constant(2.0f);
  effect->renderer.render_mode = ParticleRenderMode::Mesh;
  effect->renderer.mesh_axis_mode = ParticleMeshAxis::Custom;
  effect->renderer.mesh_axis = {0.0f, 1.0f, 0.0f};
  ParticleEmitter emitter;
  emitter.SetEffect(effect);
  emitter.SetTransform(glm::translate(glm::mat4(1.0f), {5.0f, 0.0f, 0.0f}));
  emitter.Emit(3);

  std::vector<ParticleMeshInstance> instances;
  emitter.AppendMeshInstances({0.5f, 1.0f, 1.0f, 1.0f}, instances);
  EXPECT_TRUE(instances.size() == 3);
  for (const ParticleMeshInstance& instance : instances) {
    // Spawned at the emitter, which sits at x = 5.
    EXPECT_NEAR(instance.transform[3].x, 5.0f, 1e-4f);
    // Size is a uniform scale: every axis of the matrix is 2 long.
    EXPECT_NEAR(glm::length(glm::vec3(instance.transform[0])), 2.0f, 1e-4f);
    EXPECT_NEAR(glm::length(glm::vec3(instance.transform[1])), 2.0f, 1e-4f);
    EXPECT_NEAR(glm::length(glm::vec3(instance.transform[2])), 2.0f, 1e-4f);
    EXPECT_NEAR(instance.color.r, 0.5f, 1e-5f);
  }
}

// With a custom axis every particle turns around it, so the axis itself
// stays put. A random axis differs between particles and holds for life.
WIESEL_TEST(ParticleMeshRotationTurnsAroundItsAxis) {
  auto effect = MakeEffect();
  effect->main.start_rotation = ParticleValue::Constant(90.0f);
  effect->renderer.render_mode = ParticleRenderMode::Mesh;
  effect->renderer.mesh_axis_mode = ParticleMeshAxis::Custom;
  effect->renderer.mesh_axis = {0.0f, 0.0f, 1.0f};
  ParticleEmitter emitter;
  emitter.SetEffect(effect);
  emitter.Emit(1);

  std::vector<ParticleMeshInstance> custom;
  emitter.AppendMeshInstances(glm::vec4(1.0f), custom);
  EXPECT_TRUE(custom.size() == 1);
  glm::vec3 turned_z = glm::vec3(custom[0].transform * glm::vec4(0, 0, 1, 0));
  glm::vec3 turned_x = glm::vec3(custom[0].transform * glm::vec4(1, 0, 0, 0));
  EXPECT_NEAR(turned_z.z, 1.0f, 1e-4f);
  // A quarter turn takes X off itself.
  EXPECT_NEAR(turned_x.x, 0.0f, 1e-4f);

  effect->renderer.mesh_axis_mode = ParticleMeshAxis::Random;
  emitter.Emit(1);
  std::vector<ParticleMeshInstance> first;
  emitter.AppendMeshInstances(glm::vec4(1.0f), first);
  Run(emitter, 0.5f);
  std::vector<ParticleMeshInstance> later;
  emitter.AppendMeshInstances(glm::vec4(1.0f), later);
  EXPECT_TRUE(first.size() == 2 && later.size() == 2);
  // No rotation over lifetime here, so each keeps the pose it was born with.
  for (int column = 0; column < 3; column++) {
    EXPECT_NEAR(glm::distance(glm::vec3(first[0].transform[column]),
                              glm::vec3(later[0].transform[column])),
                0.0f, 1e-4f);
  }
  // The two particles got different axes.
  EXPECT_TRUE(glm::distance(glm::vec3(first[0].transform[0]),
                            glm::vec3(first[1].transform[0])) > 1e-3f);
}

// One batch per effect, whichever emitters the particles come from.
WIESEL_TEST(ParticlesShineInTheirColorAndSize) {
  auto effect = MakeEffect();
  effect->main.start_size = ParticleValue::Constant(0.5f);
  effect->main.start_color =
      ParticleColor::Constant({1.0f, 0.5f, 0.25f, 0.5f});
  ParticleEmitter emitter;
  emitter.SetEffect(effect);
  emitter.SetTransform(glm::translate(glm::mat4(1.0f), {5.0f, 0.0f, 0.0f}));
  emitter.Emit(12);

  std::vector<ParticleLight> lights;
  emitter.AppendLights(glm::vec4(1.0f), lights);
  EXPECT_TRUE(lights.empty());

  effect->lights.enabled = true;
  effect->lights.max_lights = 100;
  effect->lights.range = 6.0f;
  effect->lights.size_affects_range = true;
  effect->lights.intensity = 4.0f;
  emitter.AppendLights({0.5f, 1.0f, 1.0f, 1.0f}, lights);
  EXPECT_TRUE(lights.size() == 12);
  EXPECT_NEAR(lights[0].position.x, 5.0f, 1e-4f);
  EXPECT_NEAR(lights[0].color.x, 0.5f, 1e-4f);
  EXPECT_NEAR(lights[0].color.y, 0.5f, 1e-4f);
  EXPECT_NEAR(lights[0].intensity, 2.0f, 1e-4f);
  EXPECT_NEAR(lights[0].range, 3.0f, 1e-4f);

  lights.clear();
  effect->lights.max_lights = 5;
  emitter.AppendLights(glm::vec4(1.0f), lights);
  EXPECT_TRUE(lights.size() == 5);

  lights.clear();
  effect->lights.ratio = 0.0f;
  emitter.AppendLights(glm::vec4(1.0f), lights);
  EXPECT_TRUE(lights.empty());
}

WIESEL_TEST(ParticleSystemBatchesMeshParticlesByEffect) {
  Scene scene;
  ParticleSystem particles;
  auto effect = MakeEffect();
  effect->renderer.render_mode = ParticleRenderMode::Mesh;
  effect->renderer.mesh_model =
      AssetHandle::FromString("00000000-0000-4000-8000-000000000002");
  effect->renderer.mesh_index = 3;
  effect->renderer.mesh_shadows = false;

  entt::entity handles[2];
  for (entt::entity& handle : handles) {
    Entity entity = scene.CreateEntity("fx");
    entity.AddComponent<ParticleEmitterComponent>().play_on_start = false;
    handle = entity.handle();
    ParticleEmitter* emitter = particles.GetEmitter(scene, handle);
    emitter->SetEffect(effect);
    emitter->Emit(4);
  }

  const auto& batches = particles.GetMeshBatches(scene, 1);
  EXPECT_TRUE(batches.size() == 1);
  if (batches.size() != 1) {
    return;
  }
  EXPECT_TRUE(batches[0]->instances.size() == 8);
  EXPECT_TRUE(batches[0]->binding.model_handle == effect->renderer.mesh_model);
  EXPECT_TRUE(batches[0]->binding.mesh_index == 3);
  EXPECT_TRUE(!batches[0]->binding.receive_shadows);

  // Asked again in the same frame, nothing is gathered twice.
  EXPECT_TRUE(particles.GetMeshBatches(scene, 1)[0]->instances.size() == 8);

  // A billboard effect yields no mesh batch.
  effect->renderer.render_mode = ParticleRenderMode::Billboard;
  EXPECT_TRUE(particles.GetMeshBatches(scene, 2).empty());
}

WIESEL_TEST(ParticleMeshSettingsSurviveSerialization) {
  ParticleEffectData effect;
  effect.renderer.render_mode = ParticleRenderMode::Mesh;
  effect.renderer.mesh_model =
      AssetHandle::FromString("00000000-0000-4000-8000-000000000002");
  effect.renderer.mesh_material =
      AssetHandle::FromString("00000000-0000-4000-8000-000000000003");
  effect.renderer.mesh_index = 2;
  effect.renderer.mesh_axis_mode = ParticleMeshAxis::Custom;
  effect.renderer.mesh_axis = {1.0f, 0.0f, 0.0f};
  effect.renderer.mesh_shadows = false;

  ParticleEffectData loaded;
  DeserializeParticleEffect(SerializeParticleEffect(effect), loaded);
  EXPECT_TRUE(loaded.renderer.render_mode == ParticleRenderMode::Mesh);
  EXPECT_TRUE(loaded.renderer.mesh_model == effect.renderer.mesh_model);
  EXPECT_TRUE(loaded.renderer.mesh_material == effect.renderer.mesh_material);
  EXPECT_TRUE(loaded.renderer.mesh_index == 2);
  EXPECT_TRUE(loaded.renderer.mesh_axis_mode == ParticleMeshAxis::Custom);
  EXPECT_NEAR(loaded.renderer.mesh_axis.x, 1.0f, 1e-6f);
  EXPECT_TRUE(!loaded.renderer.mesh_shadows);

  // The model and material load with the effect.
  std::vector<AssetHandle> dependencies = effect.CollectDependencies();
  EXPECT_TRUE(std::find(dependencies.begin(), dependencies.end(),
                        effect.renderer.mesh_model) != dependencies.end());
  EXPECT_TRUE(std::find(dependencies.begin(), dependencies.end(),
                        effect.renderer.mesh_material) != dependencies.end());
}

WIESEL_TEST(ParticleConeLeansOutwardWithinItsAngle) {
  auto effect = MakeEffect();
  effect->main.start_speed = ParticleValue::Constant(1.0f);
  effect->shape.type = ParticleShapeType::Cone;
  effect->shape.radius = 1.0f;
  effect->shape.angle = 30.0f;

  ParticleEmitter emitter;
  emitter.SetEffect(effect);
  emitter.Emit(200);
  float min_up = 1.0f;
  for (const Particle& particle : emitter.particles()) {
    min_up = glm::min(min_up, glm::normalize(particle.velocity).y);
  }
  // cos(30 deg) is the most any particle may lean.
  EXPECT_GT(min_up, 0.865f);
  EXPECT_LT(min_up, 0.95f);
}

WIESEL_TEST(ParticlePrewarmStartsFull) {
  auto effect = MakeEffect();
  effect->main.looping = true;
  effect->main.prewarm = true;
  effect->main.duration = 2.0f;
  effect->main.start_lifetime = ParticleValue::Constant(2.0f);
  effect->emission.rate_over_time = ParticleValue::Constant(50.0f);

  ParticleEmitter emitter;
  emitter.SetEffect(effect);
  emitter.Play();
  emitter.Simulate(kStep, {});
  // One full cycle of emission is already in the air on the first frame.
  EXPECT_GT(emitter.GetParticleCount(), 90.0);
}

WIESEL_TEST(ParticleEffectSurvivesSerialization) {
  ParticleEffectData effect;
  effect.main.duration = 3.5f;
  effect.main.looping = false;
  effect.main.start_speed = ParticleValue::Range(1.0f, 4.0f);
  effect.main.start_size = ParticleValue::Curve(0.5f, 2.0f, 3.0f);
  effect.main.start_color = ParticleColor::Gradient(
      glm::vec4(1.0f, 0.5f, 0.25f, 1.0f), glm::vec4(0.0f, 0.0f, 0.0f, 0.0f));
  effect.main.simulation_space = ParticleSpace::World;
  effect.main.stop_action = ParticleStopAction::DestroyEntity;
  ParticleBurst burst;
  burst.time = 0.25f;
  burst.cycles = 4;
  effect.emission.bursts.push_back(burst);
  effect.shape.type = ParticleShapeType::Box;
  effect.shape.box_size = {1.0f, 2.0f, 3.0f};
  effect.noise.enabled = true;
  effect.noise.octaves = 3;
  effect.collision.enabled = true;
  effect.collision.mode = ParticleCollisionMode::Plane;
  effect.collision.collision_mask = 0x00F0;
  effect.sub_emitters.enabled = true;
  ParticleSubEmitter sub;
  sub.trigger = ParticleSubEmitterTrigger::Collision;
  sub.effect = AssetHandle::Generate();
  sub.inherit_color = true;
  effect.sub_emitters.emitters.push_back(sub);
  effect.texture_sheet.enabled = true;
  effect.texture_sheet.tiles_x = 8;
  effect.trails.enabled = true;
  effect.trails.max_points = 12;
  effect.lights.enabled = true;
  effect.lights.ratio = 0.25f;
  effect.lights.max_lights = 3;
  effect.lights.range = 2.5f;
  effect.lights.size_affects_range = true;
  effect.lights.intensity = 1.5f;
  effect.renderer.texture = AssetHandle::Generate();
  effect.renderer.blend_mode = ParticleBlendMode::Additive;
  effect.renderer.render_mode = ParticleRenderMode::StretchedBillboard;
  effect.renderer.soft_distance = 0.75f;
  effect.renderer.glow = 0.6f;

  nlohmann::json first = SerializeParticleEffect(effect);
  ParticleEffectData loaded;
  DeserializeParticleEffect(first, loaded);
  nlohmann::json second = SerializeParticleEffect(loaded);
  EXPECT_TRUE(first == second);

  EXPECT_NEAR(loaded.main.duration, 3.5f, 1e-5f);
  EXPECT_TRUE(loaded.main.start_size.mode == ParticleValueMode::Curve);
  EXPECT_NEAR(loaded.main.start_size.Evaluate(1.0f, 0.0f), 6.0f, 1e-3f);
  EXPECT_TRUE(loaded.emission.bursts.size() == 1);
  EXPECT_TRUE(loaded.sub_emitters.emitters[0].effect == sub.effect);
  EXPECT_TRUE(loaded.renderer.texture == effect.renderer.texture);
  EXPECT_NEAR(loaded.renderer.glow, 0.6f, 1e-6f);
  EXPECT_TRUE(loaded.CollectDependencies().size() == 2);
}

WIESEL_TEST(ParticleEffectLoadsFromPartialJson) {
  // A file written before a setting existed keeps that setting's default.
  nlohmann::json j = nlohmann::json::parse(R"({
    "version": 1,
    "main": {"duration": 9.0},
    "emission": {"bursts": [{"time": 0.5}]}
  })");
  ParticleEffectData effect;
  DeserializeParticleEffect(j, effect);
  EXPECT_NEAR(effect.main.duration, 9.0f, 1e-5f);
  EXPECT_TRUE(effect.main.looping);
  EXPECT_TRUE(effect.emission.bursts.size() == 1);
  EXPECT_NEAR(effect.emission.bursts[0].time, 0.5f, 1e-5f);
  EXPECT_NEAR(effect.emission.bursts[0].count.Evaluate(0.0f, 0.0f), 20.0f,
              1e-4f);
  EXPECT_TRUE(effect.shape.type == ParticleShapeType::Cone);
  // An effect from before the glow setting stays out of selective bloom.
  EXPECT_NEAR(effect.renderer.glow, 0.0f, 1e-6f);
}

// What a draw is told of its look, for particles, trails and lines alike.
WIESEL_TEST(ParticleLookCarriesBlendSoftnessAndGlow) {
  ParticlePushConstant look =
      MakeParticleLook(ParticleBlendMode::Additive, 0.5f, 0.25f);
  EXPECT_NEAR(look.additive, 1.0f, 1e-6f);
  EXPECT_NEAR(look.premultiplied, 0.0f, 1e-6f);
  EXPECT_NEAR(look.soft_distance, 0.5f, 1e-6f);
  EXPECT_NEAR(look.glow, 0.25f, 1e-6f);

  // Values out of range are brought back in.
  look = MakeParticleLook(ParticleBlendMode::Premultiplied, -1.0f, 3.0f);
  EXPECT_NEAR(look.additive, 0.0f, 1e-6f);
  EXPECT_NEAR(look.premultiplied, 1.0f, 1e-6f);
  EXPECT_NEAR(look.soft_distance, 0.0f, 1e-6f);
  EXPECT_NEAR(look.glow, 1.0f, 1e-6f);

  look = MakeParticleLook(ParticleBlendMode::Alpha, 0.0f, -2.0f);
  EXPECT_NEAR(look.additive + look.premultiplied, 0.0f, 1e-6f);
  EXPECT_NEAR(look.glow, 0.0f, 1e-6f);
}

WIESEL_TEST(ParticleEmitterComponentSurvivesSerialization) {
  Scene scene;
  Entity entity = scene.CreateEntity("emitter");
  auto& component = entity.AddComponent<ParticleEmitterComponent>();
  component.effect = AssetHandle::Generate();
  component.play_on_start = false;
  component.rate_scale = 2.5f;
  component.tint = {0.1f, 0.2f, 0.3f, 0.4f};
  AssetHandle effect = component.effect;

  nlohmann::json j;
  ComponentRegistry::SerializeAll(entity, j);
  EXPECT_TRUE(j.contains("ParticleEmitter"));

  Entity copy = scene.CreateEntity("copy");
  nlohmann::json only;
  only["ParticleEmitter"] = j["ParticleEmitter"];
  ComponentRegistry::DeserializeAll(copy, only, &scene);
  EXPECT_TRUE(copy.HasComponent<ParticleEmitterComponent>());
  auto& loaded = copy.GetComponent<ParticleEmitterComponent>();
  EXPECT_TRUE(loaded.effect == effect);
  EXPECT_TRUE(!loaded.play_on_start);
  EXPECT_NEAR(loaded.rate_scale, 2.5f, 1e-5f);
  EXPECT_NEAR(loaded.tint.a, 0.4f, 1e-5f);
}
