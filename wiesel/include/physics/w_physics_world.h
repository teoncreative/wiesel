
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
#include <memory>
#include <set>
#include <unordered_map>
#include "w_pch.h"

namespace JPH {
class PhysicsSystem;
class TempAllocator;
class JobSystem;
class Shape;
class Constraint;
}  // namespace JPH

namespace wiesel {

class Scene;
class BroadPhaseLayerInterfaceImpl;
class ObjectVsBroadPhaseLayerFilterImpl;
class ObjectLayerPairFilterImpl;
class WieselContactListener;
struct TransformComponent;

struct RaycastHit {
  entt::entity entity = entt::null;
  glm::vec3 point{0.0f};
  glm::vec3 normal{0.0f};
  float distance = 0.0f;
};

// Ordered contact pair for Enter/Stay/Exit tracking
struct ContactPair {
  entt::entity a;
  entt::entity b;

  ContactPair(entt::entity x, entt::entity y) {
    if (x < y) {
      a = x;
      b = y;
    } else {
      a = y;
      b = x;
    }
  }

  bool operator<(const ContactPair& o) const {
    if (a != o.a) {
      return a < o.a;
    }
    return b < o.b;
  }

  bool operator==(const ContactPair& o) const { return a == o.a && b == o.b; }
};

class PhysicsWorld {
 public:
  explicit PhysicsWorld(Scene* scene);
  ~PhysicsWorld();

  PhysicsWorld(const PhysicsWorld&) = delete;
  PhysicsWorld& operator=(const PhysicsWorld&) = delete;

  // Body lifecycle
  void CreateBody(entt::entity entity);
  void DestroyBody(entt::entity entity);

  // Create bodies for any new entities that have collider + optional rigidbody
  void EnsureBodiesExist();

  // Rebuild a body whose properties changed (type, mass, etc.)
  void RecreateBodyIfNeeded(entt::entity entity);

  // Constraint lifecycle. Builds constraints whose bodies now both exist,
  // rebuilds ones whose settings or bodies changed, and drops ones whose
  // bodies went away.
  void EnsureConstraintsExist();
  void DestroyConstraint(entt::entity entity);

  // Solver iterations per step. Long constraint chains need more than the
  // default: error propagates one link per iteration, so a twenty segment rope
  // solved with two position steps hangs visibly longer than its own length no
  // matter how stiff each link is on its own.
  void SetSolverIterations(int velocity_steps, int position_steps);
  int GetVelocitySteps() const { return velocity_steps_; }
  int GetPositionSteps() const { return position_steps_; }

  // Simulation for one frame. Pushes transform changes made by game code into
  // Jolt, runs as many fixed steps as the accumulated time allows, writes
  // interpolated transforms back to the ECS, then dispatches contacts.
  void Update(float delta_time);

  // Physics runs on a fixed step so that constraint solving is stable and
  // reproducible; rendering interpolates between the last two steps. Raising
  // the rate costs CPU but makes constraint chains (ropes, joints) behave.
  // Default is 60 Hz.
  void SetFixedTimeStep(float step);
  WIESEL_GETTER_FN float GetFixedTimeStep() const { return fixed_time_step_; }

  // Upper bound on fixed steps per frame. Without it, a frame that takes
  // longer than the time it simulates makes the next frame longer still. On
  // hitting the cap the leftover time is dropped, so simulation runs slower
  // than wall clock rather than spiralling. Default is 8.
  void SetMaxStepsPerFrame(int steps);
  WIESEL_GETTER_FN int GetMaxStepsPerFrame() const {
    return max_steps_per_frame_;
  }

  // How far the render transform sits between the previous fixed step and the
  // current one, in 0..1.
  WIESEL_GETTER_FN float GetInterpolationAlpha() const {
    return interpolation_alpha_;
  }

  // Queries
  bool Raycast(const glm::vec3& from, const glm::vec3& to, RaycastHit& hit,
               entt::entity ignore = entt::null) const;
  // The nearest body with a collision group in the mask. Triggers are passed
  // through.
  bool Raycast(const glm::vec3& from, const glm::vec3& to, RaycastHit& hit,
               entt::entity ignore, uint16_t collision_mask) const;
  std::vector<entt::entity> OverlapBox(const glm::vec3& center,
                                       const glm::vec3& half_extents) const;
  std::vector<entt::entity> OverlapSphere(const glm::vec3& center,
                                          float radius) const;

  void SetGravity(const glm::vec3& gravity);
  glm::vec3 GetGravity() const;

  JPH::PhysicsSystem* GetPhysicsSystem() const { return physics_system_; }

 private:
  bool CastRay(const glm::vec3& from, const glm::vec3& to, RaycastHit& hit,
               entt::entity ignore, std::optional<uint16_t> mask) const;
  glm::vec3 GetColliderOffset(entt::entity entity) const;
  JPH::Shape* CreateShapeForEntity(entt::entity entity) const;

  // ECS -> Jolt, for game-code driven changes. `duration` is how long this
  // frame's steps take together.
  void SyncTransformsFromECS(float duration);
  void StepOnce();               // one fixed step, then record the new pose
  bool BuildConstraint(entt::entity entity);
  void BreakOverloadedConstraints();  // drop any past their break force
  void CaptureBodyPoses();       // Jolt -> prev/current interpolation state
  void InterpolateTransformsToECS();  // prev/current -> ECS, using the alpha
  void DetectContacts();  // drain buffered contacts, dispatch callbacks

  Scene* scene_;

  // Jolt core
  JPH::PhysicsSystem* physics_system_ = nullptr;
  JPH::TempAllocator* temp_allocator_ = nullptr;
  JPH::JobSystem* job_system_ = nullptr;
  std::unique_ptr<BroadPhaseLayerInterfaceImpl> bp_layer_interface_;
  std::unique_ptr<ObjectVsBroadPhaseLayerFilterImpl> obj_vs_bp_filter_;
  std::unique_ptr<ObjectLayerPairFilterImpl> obj_layer_pair_filter_;
  std::unique_ptr<WieselContactListener> contact_listener_;

  // Entity -> Jolt body data
  struct BodyData {
    uint32_t body_id_raw = ~0u;
    bool is_sensor = false;

    // Poses from the last two fixed steps. Rendering shows a blend of the two
    // rather than the raw simulation pose, which is what keeps motion smooth
    // when the fixed step and the frame rate disagree.
    glm::vec3 prev_position{0.0f};
    glm::quat prev_rotation{1.0f, 0.0f, 0.0f, 0.0f};
    glm::vec3 curr_position{0.0f};
    glm::quat curr_rotation{1.0f, 0.0f, 0.0f, 0.0f};

    // The last transform this class wrote into the ECS. Game code moving a
    // body is detected by the ECS transform no longer matching this, which the
    // generic dirty flag cannot tell us because interpolation dirties the
    // transform every frame by design.
    glm::vec3 written_position{0.0f};
    glm::vec3 written_rotation{0.0f};
  };

  std::unordered_map<entt::entity, BodyData> bodies_;

  // Entity -> its constraint. The body IDs it was built against are kept so
  // that a body recreated underneath it can be noticed, since a Jolt
  // constraint holds pointers that do not survive that.
  struct ConstraintData {
    JPH::Constraint* constraint = nullptr;
    uint32_t body_a_raw = ~0u;
    uint32_t body_b_raw = ~0u;
  };

  std::unordered_map<entt::entity, ConstraintData> constraints_;

  // Jolt's own defaults.
  int velocity_steps_ = 10;
  int position_steps_ = 2;

  float fixed_time_step_ = 1.0f / 60.0f;
  int max_steps_per_frame_ = 8;
  float accumulator_ = 0.0f;
  float interpolation_alpha_ = 0.0f;

  // Contact tracking
  std::set<ContactPair> prev_solid_contacts_;
  std::set<ContactPair> prev_trigger_contacts_;
};

}  // namespace wiesel
