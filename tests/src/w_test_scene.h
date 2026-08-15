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

//
// Scene builders shared by the test files. Each of them had its own copy of
// these before, which meant a floor was 1 unit thick in one file and
// something else in another, and a test reading "rests at y = 1.0" could not
// be checked against a neighbouring file without rereading its helpers.
//

#include "physics/w_collider.h"
#include "physics/w_physics_world.h"
#include "physics/w_rigidbody.h"
#include "scene/w_entity.h"
#include "scene/w_scene.h"

namespace wiesel::test {

// The rate every test steps at unless it says otherwise.
inline constexpr float kStep = 1.0f / 60.0f;

// Static floor 1 unit thick, centred on `y`, so its top surface is at
// y + 0.5. A box of half-extent 0.5 dropped onto the default floor comes to
// rest with its origin at 1.0.
inline Entity MakeFloor(Scene& scene, float y = 0.0f, bool trigger = false) {
  Entity entity = scene.CreateEntity("floor");
  entity.GetComponent<TransformComponent>().SetPosition({0.0f, y, 0.0f});

  auto& collider = entity.AddComponent<BoxColliderComponent>();
  collider.half_extents = {50.0f, 0.5f, 50.0f};
  collider.is_trigger = trigger;

  auto& rb = entity.AddComponent<RigidBodyComponent>();
  rb.type = RigidBodyType::Static;
  return entity;
}

inline Entity MakeBox(Scene& scene, const glm::vec3& position,
                      float half = 0.5f, float mass = 1.0f) {
  Entity entity = scene.CreateEntity("box");
  entity.GetComponent<TransformComponent>().SetPosition(position);

  auto& collider = entity.AddComponent<BoxColliderComponent>();
  collider.half_extents = {half, half, half};

  auto& rb = entity.AddComponent<RigidBodyComponent>();
  rb.type = RigidBodyType::Dynamic;
  rb.mass = mass;
  return entity;
}

// Capsule of radius 0.3 and cylinder height 1.0, so half its length is 0.8.
// On the default floor it rests with its origin at about 1.31.
inline Entity MakeCapsule(Scene& scene, const glm::vec3& position,
                          float mass = 70.0f) {
  Entity entity = scene.CreateEntity("capsule");
  entity.GetComponent<TransformComponent>().SetPosition(position);

  auto& collider = entity.AddComponent<CapsuleColliderComponent>();
  collider.radius = 0.3f;
  collider.height = 1.0f;

  auto& rb = entity.AddComponent<RigidBodyComponent>();
  rb.type = RigidBodyType::Dynamic;
  rb.mass = mass;
  return entity;
}

// Height at which a default capsule rests on the default floor.
inline constexpr float kCapsuleRestHeight = 1.31f;

// Advances by whole fixed steps. Feeding exactly one step of time per call
// leaves the accumulator empty, so the result is the state after N steps
// rather than N steps plus a partial one.
//
// Bodies and constraints are ensured before each step, in that order, because
// that is what a real frame does: PhysicsBodySystem runs ahead of
// PhysicsSimulationSystem. A test that forgets the ensure step gets a scene
// with no bodies in it and assertions that quietly measure nothing.
inline void StepN(Scene& scene, int steps, float step = kStep) {
  PhysicsWorld& physics = scene.GetPhysicsWorld();
  for (int i = 0; i < steps; i++) {
    physics.EnsureBodiesExist();
    physics.EnsureConstraintsExist();
    physics.Update(step);
  }
}

// A scene with physics pinned to the test step rate.
inline void SetUpScene(Scene& scene, float step = kStep) {
  scene.GetPhysicsWorld().SetFixedTimeStep(step);
}

}  // namespace wiesel::test
