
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

#include "scene/w_components.h"

namespace wiesel {

enum class RigidBodyType : uint8_t { Static = 0, Kinematic = 1, Dynamic = 2 };

// How carefully a body is checked for collisions when moving fast. Maps to
// Jolt's EMotionQuality. Ignored on static bodies, which never move.
enum class MotionQuality : uint8_t {
  // Step the body discretely. Cheapest, and the default. A body moving far
  // enough in one step passes straight through thin geometry.
  Discrete = 0,
  // Sweep the shape from start to destination each step, so a fast body cannot
  // tunnel through thin geometry. A long thin body spinning fast can still
  // tunnel. Costs more, and the body appears to slow down on impact because
  // time is taken from it at the point of first contact.
  LinearCast = 1,
};

struct RigidBodyComponent : public IComponent {
  RigidBodyComponent() = default;
  RigidBodyComponent(const RigidBodyComponent&) = default;

  RigidBodyType type = RigidBodyType::Static;
  float mass = 1.0f;
  float friction = 0.5f;
  float restitution = 0.0f;
  float linear_damping = 0.0f;
  float angular_damping = 0.05f;
  MotionQuality motion_quality = MotionQuality::Discrete;
  bool lock_position_x = false;
  bool lock_position_y = false;
  bool lock_position_z = false;
  bool lock_rotation_x = false;
  bool lock_rotation_y = false;
  bool lock_rotation_z = false;

  // Set to true when body properties change that require body recreation
  // (e.g. type change). Transform changes are handled via TransformComponent.
  bool needs_recreate = true;

  // Runtime only - set by PhysicsWorld after body creation
  uint32_t body_id_raw = ~0u;
  void* physics_system_ptr = nullptr;

  // What the body starts with. Entities get their body before the next step,
  // so velocities and impulses given to a new one wait here until then.
  glm::vec3 start_linear_velocity{0.0f};
  glm::vec3 start_angular_velocity{0.0f};
  glm::vec3 start_point_impulse{0.0f};  // sum of the impulses at a position
  glm::vec3 start_point_moment{0.0f};   // and of their moments about the origin

  // Runtime API - reads/writes Jolt state through body_id_raw. Forces only act
  // during a step and do nothing while there is no body.
  bool HasBody() const;

  glm::vec3 GetLinearVelocity() const;
  void SetLinearVelocity(const glm::vec3& v);

  glm::vec3 GetAngularVelocity() const;
  void SetAngularVelocity(const glm::vec3& v);

  void AddForce(const glm::vec3& force);
  void AddImpulse(const glm::vec3& impulse);
  void AddForceAtPosition(const glm::vec3& force, const glm::vec3& position);
  void AddImpulseAtPosition(const glm::vec3& impulse,
                            const glm::vec3& position);
  void AddTorque(const glm::vec3& torque);

  // Setters that update both the component field AND the live Jolt body
  void SetFrictionRuntime(float v);
  void SetRestitutionRuntime(float v);
  void SetLinearDampingRuntime(float v);
  void SetAngularDampingRuntime(float v);
  void SetMassRuntime(float v);
  void SetMotionQualityRuntime(MotionQuality v);
};

}  // namespace wiesel
