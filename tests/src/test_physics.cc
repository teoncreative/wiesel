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
// Physics regression tests. These drive PhysicsWorld directly rather than
// going through Scene::OnUpdate, so they need no scripting, audio or
// networking, and a failure points at physics rather than at whatever else
// a full frame touches.
//

#include "physics/w_constraint.h"
#include "w_test.h"
#include "w_test_scene.h"

using namespace wiesel;
using namespace wiesel::test;

// The claim the fixed timestep was built to make: the same setup stepped the
// same way lands in the same place, every time. Without a fixed step this
// could not hold, because the step size would vary with frame timing.
WIESEL_TEST(PhysicsIsDeterministicAcrossRuns) {
  glm::vec3 first{0.0f};
  glm::vec3 second{0.0f};

  for (int run = 0; run < 2; run++) {
    Scene scene;
    SetUpScene(scene);
    MakeFloor(scene);
    // Off-center and rotated, so the result depends on rotation and contact
    // resolution rather than on a straight vertical drop.
    Entity box = MakeBox(scene, {0.3f, 4.0f, -0.2f});
    box.GetComponent<TransformComponent>().SetRotation({15.0f, 30.0f, 45.0f});

    StepN(scene, 180);

    glm::vec3 position = box.GetComponent<TransformComponent>().GetPosition();
    if (run == 0) {
      first = position;
    } else {
      second = position;
    }
  }

  EXPECT_NEAR(first.x, second.x, 1e-6);
  EXPECT_NEAR(first.y, second.y, 1e-6);
  EXPECT_NEAR(first.z, second.z, 1e-6);
}

// Frame rate must not change the simulation. Sixty frames of one step each
// and thirty frames of two steps each cover the same simulated time, so they
// have to agree; before the accumulator existed they would not have.
WIESEL_TEST(SimulationIsIndependentOfFrameRate) {
  auto run = [](float frame_delta, int frames) {
    Scene scene;
    SetUpScene(scene);
    MakeFloor(scene);
    Entity box = MakeBox(scene, {0.0f, 3.0f, 0.0f});
    scene.GetPhysicsWorld().EnsureBodiesExist();
    for (int i = 0; i < frames; i++) {
      scene.GetPhysicsWorld().Update(frame_delta);
    }
    return box.GetComponent<TransformComponent>().GetPosition();
  };

  glm::vec3 at_60 = run(kStep, 120);
  glm::vec3 at_30 = run(kStep * 2.0f, 60);

  EXPECT_NEAR(at_60.y, at_30.y, 1e-4);
}

// A body under gravity should fall, and land on the floor rather than through
// it. Loose bounds on purpose: this is a smoke test for the whole step
// pipeline, not a check of Jolt's integrator.
WIESEL_TEST(BodyFallsAndRestsOnFloor) {
  Scene scene;
  SetUpScene(scene);
  MakeFloor(scene);
  Entity box = MakeBox(scene, {0.0f, 5.0f, 0.0f});
  scene.GetPhysicsWorld().EnsureBodiesExist();

  StepN(scene, 300);

  float y = box.GetComponent<TransformComponent>().GetPosition().y;
  // Floor top sits at 0.5, box half-extent is 0.5, so resting height is 1.0.
  EXPECT_NEAR(y, 1.0f, 0.15f);
}

// Gravity has to actually be integrated: after a short fall the body should
// be measurably lower and moving downward.
WIESEL_TEST(GravityAcceleratesDownward) {
  Scene scene;
  SetUpScene(scene);
  Entity box = MakeBox(scene, {0.0f, 100.0f, 0.0f});
  scene.GetPhysicsWorld().EnsureBodiesExist();

  StepN(scene, 60);

  auto& rb = box.GetComponent<RigidBodyComponent>();
  EXPECT_LT(box.GetComponent<TransformComponent>().GetPosition().y, 100.0f);
  EXPECT_LT(rb.GetLinearVelocity().y, -1.0f);
}

// The rope primitive. A distance constraint to the world should stop a body
// falling past its rest length, which is the whole reason the spec asked for
// this type.
WIESEL_TEST(DistanceConstraintHoldsBodyUp) {
  Scene scene;
  SetUpScene(scene);

  Entity box = MakeBox(scene, {0.0f, 5.0f, 0.0f});
  auto& constraint = box.AddComponent<ConstraintComponent>();
  constraint.type = ConstraintType::Distance;
  // Default UUID means anchored to the world.
  constraint.anchor_a = {0.0f, 0.0f, 0.0f};
  constraint.anchor_b = {0.0f, 7.0f, 0.0f};
  constraint.min_distance = 0.0f;
  constraint.max_distance = 2.0f;

  StepN(scene, 240);

  float y = box.GetComponent<TransformComponent>().GetPosition().y;
  // Anchored at y = 7 with 2m of slack, so it should hang around y = 5 and
  // must not have kept falling.
  EXPECT_GT(y, 4.0f);
  EXPECT_LT(y, 7.1f);
}

// Break force, the other thing the spec wanted as data. A heavy body on a
// constraint that gives way easily should snap it and resume falling.
WIESEL_TEST(ConstraintBreaksUnderLoad) {
  Scene scene;
  SetUpScene(scene);

  Entity box = MakeBox(scene, {0.0f, 5.0f, 0.0f}, 0.5f, 500.0f);
  auto& constraint = box.AddComponent<ConstraintComponent>();
  constraint.type = ConstraintType::Distance;
  constraint.anchor_b = {0.0f, 7.0f, 0.0f};
  constraint.min_distance = 0.0f;
  constraint.max_distance = 2.0f;
  // Far below the weight it is asked to hold.
  constraint.break_force = 1.0f;

  StepN(scene, 120);

  EXPECT_TRUE(box.GetComponent<ConstraintComponent>().broken);
  EXPECT_LT(box.GetComponent<TransformComponent>().GetPosition().y, 4.0f);
}

// A constraint with a break force it never reaches must survive, so that the
// test above is measuring the threshold rather than a constraint that always
// breaks.
WIESEL_TEST(ConstraintSurvivesBelowBreakForce) {
  Scene scene;
  SetUpScene(scene);

  Entity box = MakeBox(scene, {0.0f, 5.0f, 0.0f}, 0.5f, 1.0f);
  auto& constraint = box.AddComponent<ConstraintComponent>();
  constraint.type = ConstraintType::Distance;
  constraint.anchor_b = {0.0f, 7.0f, 0.0f};
  constraint.min_distance = 0.0f;
  constraint.max_distance = 2.0f;
  constraint.break_force = 1.0e6f;

  StepN(scene, 120);

  EXPECT_TRUE(!box.GetComponent<ConstraintComponent>().broken);
  EXPECT_GT(box.GetComponent<TransformComponent>().GetPosition().y, 4.0f);
}

// Setting a transform on a dynamic body has to reach Jolt. This is the case
// the written-pose comparison in SyncTransformsFromECS exists to handle, and
// the one most likely to break silently if that logic is wrong.
WIESEL_TEST(GameCodeCanTeleportDynamicBody) {
  Scene scene;
  SetUpScene(scene);
  MakeFloor(scene);
  Entity box = MakeBox(scene, {0.0f, 3.0f, 0.0f});
  scene.GetPhysicsWorld().EnsureBodiesExist();

  StepN(scene, 30);

  box.GetComponent<TransformComponent>().SetPosition({10.0f, 20.0f, -5.0f});
  // One step: enough for the move to reach Jolt, not enough for gravity to
  // carry it far from where it was put.
  StepN(scene, 1);

  glm::vec3 position = box.GetComponent<TransformComponent>().GetPosition();
  EXPECT_NEAR(position.x, 10.0f, 0.05f);
  EXPECT_NEAR(position.y, 20.0f, 0.05f);
  EXPECT_NEAR(position.z, -5.0f, 0.05f);
}

// Raising the rate must not change where things end up, which is what makes
// the spec's "raise it to 90-120 Hz for constraint chains" advice safe.
//
// Resting position rather than mid-fall position, on purpose: a body at rest
// has prev and current poses that agree, so the comparison is not confounded
// by the render lag documented in the next test.
WIESEL_TEST(RaisingTheRateDoesNotChangeWhereBodiesSettle) {
  auto settle = [](float step) {
    Scene scene;
    scene.GetPhysicsWorld().SetFixedTimeStep(step);
    MakeFloor(scene);
    Entity box = MakeBox(scene, {0.0f, 5.0f, 0.0f});
    scene.GetPhysicsWorld().EnsureBodiesExist();
    // Two seconds of simulated time either way.
    int steps = static_cast<int>(2.0f / step);
    for (int i = 0; i < steps; i++) {
      scene.GetPhysicsWorld().Update(step);
    }
    return box.GetComponent<TransformComponent>().GetPosition().y;
  };

  float at_60 = settle(1.0f / 60.0f);
  float at_120 = settle(1.0f / 120.0f);

  EXPECT_NEAR(at_60, at_120, 0.02f);
}

// Rendering trails the simulation by up to one fixed step, and that is
// deliberate rather than a defect: interpolation can only blend between two
// states it already has, so the newest pose is not shown until the step after
// it is computed. Pinned here because it looks like a bug from the outside,
// and because anyone comparing a rendered transform against hand-computed
// physics will otherwise be confused by the gap.
//
// The practical consequence: a transform read right after a step is up to one
// step stale, which at 60 Hz and 20 m/s is about a third of a metre.
WIESEL_TEST(RenderTransformTrailsSimulationByAtMostOneStep) {
  Scene scene;
  SetUpScene(scene);
  Entity box = MakeBox(scene, {0.0f, 50.0f, 0.0f});
  scene.GetPhysicsWorld().EnsureBodiesExist();

  StepN(scene, 60);

  auto& rb = box.GetComponent<RigidBodyComponent>();
  float rendered = box.GetComponent<TransformComponent>().GetPosition().y;
  float speed = std::fabs(rb.GetLinearVelocity().y);

  // Gravity is -20 here, so one second of falling from 50 lands near 40.
  EXPECT_LT(rendered, 41.0f);
  EXPECT_GT(rendered, 39.0f);

  // The rendered pose is behind the simulation, never ahead of it, and by no
  // more than the distance one step covers.
  float one_step = speed * kStep;
  EXPECT_LT(40.0f - rendered, one_step + 0.01f);
}

// Mass set at runtime has to carry inertia with it. Setting only the inverse
// mass leaves a heavy body rotating like a light one, which for a game about
// hauling heavy things is the failure that matters most.
WIESEL_TEST(RuntimeMassChangeScalesInertia) {
  Scene light_scene;
  SetUpScene(light_scene);
  Entity light = MakeBox(light_scene, {0.0f, 10.0f, 0.0f}, 0.5f, 1.0f);
  StepN(light_scene, 1);

  Scene heavy_scene;
  SetUpScene(heavy_scene);
  Entity heavy = MakeBox(heavy_scene, {0.0f, 10.0f, 0.0f}, 0.5f, 1.0f);
  StepN(heavy_scene, 1);
  heavy.GetComponent<RigidBodyComponent>().SetMassRuntime(100.0f);

  const glm::vec3 torque(0.0f, 50.0f, 0.0f);
  light.GetComponent<RigidBodyComponent>().AddTorque(torque);
  heavy.GetComponent<RigidBodyComponent>().AddTorque(torque);
  StepN(light_scene, 1);
  StepN(heavy_scene, 1);

  float light_spin =
      std::fabs(light.GetComponent<RigidBodyComponent>().GetAngularVelocity().y);
  float heavy_spin =
      std::fabs(heavy.GetComponent<RigidBodyComponent>().GetAngularVelocity().y);

  EXPECT_GT(light_spin, 0.0f);
  // Inertia scales with mass, so 100x the mass is roughly 100x harder to spin.
  // The bound is loose because damping and the solver both take a small bite.
  EXPECT_LT(heavy_spin, light_spin * 0.05f);
}

// A ray with a mask goes through what is in front of what it asks for.
WIESEL_TEST(RayWithAMaskHitsOnlyItsGroups) {
  Scene scene;
  SetUpScene(scene);
  Entity near = MakeBox(scene, {0.0f, 0.0f, 2.0f});
  Entity trigger = MakeBox(scene, {0.0f, 0.0f, 4.0f});
  Entity far = MakeBox(scene, {0.0f, 0.0f, 6.0f});
  near.GetComponent<BoxColliderComponent>().collision_group =
      CollisionGroupCharacter;
  trigger.GetComponent<BoxColliderComponent>().is_trigger = true;
  // More than one group: any of them counts.
  far.GetComponent<BoxColliderComponent>().collision_group =
      CollisionGroupTerrain | CollisionGroupBuilding;
  scene.GetPhysicsWorld().EnsureBodiesExist();

  const PhysicsWorld& world = scene.GetPhysicsWorld();
  const glm::vec3 from(0.0f);
  const glm::vec3 to(0.0f, 0.0f, 10.0f);
  RaycastHit hit;
  EXPECT_TRUE(world.Raycast(from, to, hit));
  EXPECT_TRUE(hit.entity == near.handle());
  EXPECT_TRUE(
      world.Raycast(from, to, hit, entt::null, CollisionGroupBuilding));
  EXPECT_TRUE(hit.entity == far.handle());
  EXPECT_NEAR(hit.distance, 5.5f, 0.01f);
  EXPECT_TRUE(world.Raycast(from, to, hit, near.handle(), CollisionGroupAll));
  EXPECT_TRUE(hit.entity == far.handle());
  EXPECT_TRUE(
      !world.Raycast(from, to, hit, entt::null, CollisionGroupDefault));
}

// A kinematic body is moved by its transform once per frame. Its speed has to
// be the one it is moved with, no matter how many steps a frame has, or a slow
// frame throws whatever it touches.
WIESEL_TEST(KinematicBodyKeepsItsSpeedAtAnyFrameRate) {
  constexpr float kSpeed = 3.0f;
  for (int steps_per_frame : {1, 2, 6}) {
    Scene scene;
    SetUpScene(scene);
    MakeFloor(scene);
    Entity pusher = MakeBox(scene, {0.0f, 1.0f, 0.0f});
    pusher.GetComponent<RigidBodyComponent>().type = RigidBodyType::Kinematic;
    Entity box = MakeBox(scene, {1.5f, 1.0f, 0.0f});

    StepN(scene, 1);

    PhysicsWorld& physics = scene.GetPhysicsWorld();
    float delta = kStep * static_cast<float>(steps_per_frame);
    float fastest = 0.0f;
    for (int frame = 0; frame < 120 / steps_per_frame; frame++) {
      auto& transform = pusher.GetComponent<TransformComponent>();
      transform.SetPosition(transform.GetPosition() +
                            glm::vec3(kSpeed * delta, 0.0f, 0.0f));
      physics.EnsureBodiesExist();
      // Slightly more than whole steps, so that rounding drops none.
      physics.Update(delta + 1e-6f);
      EXPECT_NEAR(
          pusher.GetComponent<RigidBodyComponent>().GetLinearVelocity().x,
          kSpeed, 0.05f);
      fastest = std::max(
          fastest, box.GetComponent<RigidBodyComponent>().GetLinearVelocity().x);
    }
    EXPECT_LT(fastest, kSpeed * 1.5f);
    EXPECT_GT(fastest, kSpeed * 0.8f);
  }
}

// Frames shorter than a step come between two steps. The way a kinematic body
// makes in them must not get lost.
WIESEL_TEST(KinematicBodyMovesInFramesWithoutAStep) {
  Scene scene;
  SetUpScene(scene);
  Entity mover = MakeBox(scene, {0.0f, 1.0f, 0.0f});
  mover.GetComponent<RigidBodyComponent>().type = RigidBodyType::Kinematic;

  PhysicsWorld& physics = scene.GetPhysicsWorld();
  float x = 0.0f;
  for (int frame = 0; frame < 240; frame++) {
    x += 0.01f;
    mover.GetComponent<TransformComponent>().SetPosition({x, 1.0f, 0.0f});
    physics.EnsureBodiesExist();
    physics.Update(kStep / 4.0f + 1e-6f);
  }

  RaycastHit hit;
  EXPECT_TRUE(physics.Raycast({x, 5.0f, 0.0f}, {x, 0.0f, 0.0f}, hit));
  EXPECT_NEAR(hit.point.y, 1.5f, 0.01f);
  EXPECT_TRUE(!physics.Raycast({x + 0.56f, 5.0f, 0.0f},
                               {x + 0.56f, 0.0f, 0.0f}, hit));
}

// A script creates an entity and throws it in the same breath, before the
// entity has a body.
WIESEL_TEST(VelocityAndImpulsesBeforeTheBodyCount) {
  Scene scene;
  SetUpScene(scene);
  Entity thrown = MakeBox(scene, {0.0f, 20.0f, 0.0f});
  Entity kicked = MakeBox(scene, {5.0f, 20.0f, 0.0f}, 0.5f, 2.0f);
  Entity spun = MakeBox(scene, {10.0f, 20.0f, 0.0f});
  Entity spun_later = MakeBox(scene, {15.0f, 20.0f, 0.0f});

  thrown.GetComponent<RigidBodyComponent>().SetLinearVelocity({7.0f, 0, 0});
  EXPECT_NEAR(thrown.GetComponent<RigidBodyComponent>().GetLinearVelocity().x,
              7.0f, 1e-6);
  kicked.GetComponent<RigidBodyComponent>().AddImpulse({8.0f, 0, 0});
  spun.GetComponent<RigidBodyComponent>().AddImpulseAtPosition(
      {0, 0, 1.0f}, {10.5f, 20.0f, 0.0f});

  StepN(scene, 1);
  EXPECT_NEAR(thrown.GetComponent<RigidBodyComponent>().GetLinearVelocity().x,
              7.0f, 0.05f);
  EXPECT_NEAR(kicked.GetComponent<RigidBodyComponent>().GetLinearVelocity().x,
              4.0f, 0.05f);

  // The same push on a body that is already there.
  spun_later.GetComponent<RigidBodyComponent>().AddImpulseAtPosition(
      {0, 0, 1.0f}, {15.5f, 20.0f, 0.0f});
  glm::vec3 early = spun.GetComponent<RigidBodyComponent>().GetAngularVelocity();
  glm::vec3 late =
      spun_later.GetComponent<RigidBodyComponent>().GetAngularVelocity();
  EXPECT_LT(late.y, -1.0f);
  EXPECT_NEAR(early.y, late.y, 0.05f);
}
