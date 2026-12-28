
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "physics/w_rigidbody.h"

#include "physics/w_jolt_convert.h"

#include <Jolt/Jolt.h>
#include <Jolt/Physics/Body/BodyInterface.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/PhysicsSystem.h>

JPH_SUPPRESS_WARNINGS

namespace wiesel {

static JPH::BodyInterface& GetBodyInterface(void* sys) {
  return static_cast<JPH::PhysicsSystem*>(sys)->GetBodyInterface();
}

static JPH::BodyID GetBodyID(uint32_t raw) {
  return JPH::BodyID(raw);
}

bool RigidBodyComponent::HasBody() const {
  return physics_system_ptr != nullptr && body_id_raw != ~0u;
}

glm::vec3 RigidBodyComponent::GetLinearVelocity() const {
  if (!HasBody()) {
    return start_linear_velocity;
  }
  return ToGlm(GetBodyInterface(physics_system_ptr)
                   .GetLinearVelocity(GetBodyID(body_id_raw)));
}

void RigidBodyComponent::SetLinearVelocity(const glm::vec3& v) {
  if (!HasBody()) {
    start_linear_velocity = v;
    return;
  }
  GetBodyInterface(physics_system_ptr)
      .SetLinearVelocity(GetBodyID(body_id_raw), ToJolt(v));
}

glm::vec3 RigidBodyComponent::GetAngularVelocity() const {
  if (!HasBody()) {
    return start_angular_velocity;
  }
  return ToGlm(GetBodyInterface(physics_system_ptr)
                   .GetAngularVelocity(GetBodyID(body_id_raw)));
}

void RigidBodyComponent::SetAngularVelocity(const glm::vec3& v) {
  if (!HasBody()) {
    start_angular_velocity = v;
    return;
  }
  GetBodyInterface(physics_system_ptr)
      .SetAngularVelocity(GetBodyID(body_id_raw), ToJolt(v));
}

void RigidBodyComponent::AddForce(const glm::vec3& force) {
  if (!HasBody()) {
    return;
  }
  auto& bi = GetBodyInterface(physics_system_ptr);
  bi.ActivateBody(GetBodyID(body_id_raw));
  bi.AddForce(GetBodyID(body_id_raw), ToJolt(force));
}

void RigidBodyComponent::AddImpulse(const glm::vec3& impulse) {
  if (!HasBody()) {
    if (type == RigidBodyType::Dynamic && mass > 0.0f) {
      start_linear_velocity += impulse / mass;
    }
    return;
  }
  auto& bi = GetBodyInterface(physics_system_ptr);
  bi.ActivateBody(GetBodyID(body_id_raw));
  bi.AddImpulse(GetBodyID(body_id_raw), ToJolt(impulse));
}

void RigidBodyComponent::AddForceAtPosition(const glm::vec3& force,
                                            const glm::vec3& position) {
  if (!HasBody()) {
    return;
  }
  auto& bi = GetBodyInterface(physics_system_ptr);
  bi.ActivateBody(GetBodyID(body_id_raw));
  bi.AddForce(GetBodyID(body_id_raw), ToJolt(force),
              JPH::RVec3(position.x, position.y, position.z));
}

void RigidBodyComponent::AddImpulseAtPosition(const glm::vec3& impulse,
                                              const glm::vec3& position) {
  if (!HasBody()) {
    start_point_impulse += impulse;
    start_point_moment += glm::cross(position, impulse);
    return;
  }
  auto& bi = GetBodyInterface(physics_system_ptr);
  bi.ActivateBody(GetBodyID(body_id_raw));
  bi.AddImpulse(GetBodyID(body_id_raw), ToJolt(impulse),
                JPH::RVec3(position.x, position.y, position.z));
}

void RigidBodyComponent::AddTorque(const glm::vec3& torque) {
  if (!HasBody()) {
    return;
  }
  auto& bi = GetBodyInterface(physics_system_ptr);
  bi.ActivateBody(GetBodyID(body_id_raw));
  bi.AddTorque(GetBodyID(body_id_raw), ToJolt(torque));
}

void RigidBodyComponent::SetFrictionRuntime(float v) {
  friction = v;
  if (HasBody()) {
    GetBodyInterface(physics_system_ptr).SetFriction(GetBodyID(body_id_raw), v);
  }
}

void RigidBodyComponent::SetRestitutionRuntime(float v) {
  restitution = v;
  if (HasBody()) {
    GetBodyInterface(physics_system_ptr)
        .SetRestitution(GetBodyID(body_id_raw), v);
  }
}

void RigidBodyComponent::SetLinearDampingRuntime(float v) {
  linear_damping = v;
  if (HasBody()) {
    auto* system = static_cast<JPH::PhysicsSystem*>(physics_system_ptr);
    JPH::BodyLockWrite lock(system->GetBodyLockInterface(),
                            GetBodyID(body_id_raw));
    if (lock.Succeeded()) {
      lock.GetBody().GetMotionProperties()->SetLinearDamping(v);
    }
  }
}

void RigidBodyComponent::SetAngularDampingRuntime(float v) {
  angular_damping = v;
  if (HasBody()) {
    auto* system = static_cast<JPH::PhysicsSystem*>(physics_system_ptr);
    JPH::BodyLockWrite lock(system->GetBodyLockInterface(),
                            GetBodyID(body_id_raw));
    if (lock.Succeeded()) {
      lock.GetBody().GetMotionProperties()->SetAngularDamping(v);
    }
  }
}

void RigidBodyComponent::SetMotionQualityRuntime(MotionQuality v) {
  motion_quality = v;
  if (HasBody()) {
    // A no-op on static bodies, which have no motion properties to set.
    GetBodyInterface(physics_system_ptr)
        .SetMotionQuality(GetBodyID(body_id_raw),
                          v == MotionQuality::LinearCast
                              ? JPH::EMotionQuality::LinearCast
                              : JPH::EMotionQuality::Discrete);
  }
}

void RigidBodyComponent::SetMassRuntime(float v) {
  mass = v;
  if (HasBody() && v > 0.0f) {
    auto* system = static_cast<JPH::PhysicsSystem*>(physics_system_ptr);
    JPH::BodyLockWrite lock(system->GetBodyLockInterface(),
                            GetBodyID(body_id_raw));
    if (lock.Succeeded() && lock.GetBody().GetMotionProperties()) {
      // ScaleToMass because inertia is derived from mass and setting one
      // without the other leaves a heavy body spinning like a light one.
      // Jolt's own header says as much.
      lock.GetBody().GetMotionProperties()->ScaleToMass(v);
    }
  }
}

}  // namespace wiesel
