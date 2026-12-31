//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "systems/w_character_controller_system.h"

#include "physics/w_character_controller.h"
#include "physics/w_collider.h"
#include "physics/w_physics_world.h"
#include "physics/w_rigidbody.h"
#include "scene/w_scene.h"
#include "math/w_math.h"

namespace wiesel {

namespace {

// How far below the entity origin the collider reaches. The ground ray has to
// clear the collider before it can hit anything, because a ray that ends
// inside the character's own shape finds nothing: the cast ignores self.
float ColliderBottomOffset(entt::registry& registry, entt::entity entity) {
  if (registry.any_of<CapsuleColliderComponent>(entity)) {
    auto& c = registry.get<CapsuleColliderComponent>(entity);
    float half_length = c.height * 0.5f + c.radius;
    return half_length - c.offset.y;
  }
  if (registry.any_of<BoxColliderComponent>(entity)) {
    auto& c = registry.get<BoxColliderComponent>(entity);
    return c.half_extents.y - c.offset.y;
  }
  if (registry.any_of<SphereColliderComponent>(entity)) {
    auto& c = registry.get<SphereColliderComponent>(entity);
    return c.radius - c.offset.y;
  }
  return 0.0f;
}

// Looks straight down from the bottom of the collider for something to stand
// on, so ground_check_distance means "how far below my feet", which is the
// only reading that works across collider sizes.
//
// A ray rather than a shape cast, which means standing exactly on the lip of
// a ledge can read as airborne; a sweep would fix that and is the first thing
// to change if ledge behavior feels wrong.
bool FindGround(Scene& scene, entt::entity entity, const glm::vec3& position,
                const CharacterControllerComponent& character,
                RaycastHit& out_hit) {
  float bottom = ColliderBottomOffset(scene.GetRegistry(), entity);
  glm::vec3 from = position;
  glm::vec3 to = position - glm::vec3(0.0f,
                                      bottom + character.ground_check_distance,
                                      0.0f);
  return scene.GetPhysicsWorld().Raycast(from, to, out_hit, entity);
}

}  // namespace

void CharacterControllerSystem::Update(Scene& scene, float delta_time) {
  PROFILE_ZONE_SCOPED_N("CharacterControllerSystem::Update");
  // Physics makes no step then, and what is added to a body would pile up.
  if (delta_time <= 0.0f) {
    return;
  }
  entt::registry& registry = scene.GetRegistry();

  for (entt::entity entity :
       registry.view<CharacterControllerComponent, RigidBodyComponent,
                     TransformComponent>()) {
    auto& character = registry.get<CharacterControllerComponent>(entity);
    auto& rb = registry.get<RigidBodyComponent>(entity);
    auto& tc = registry.get<TransformComponent>(entity);

    if (!rb.HasBody() || rb.type != RigidBodyType::Dynamic) {
      continue;
    }

    RaycastHit hit;
    bool hit_something = FindGround(scene, entity, tc.GetPosition(), character,
                                    hit);

    // A surface only counts as ground if it is flat enough to stand on;
    // anything steeper is a wall the character slides down.
    float slope_cos = glm::cos(glm::radians(character.max_slope_degrees));
    character.grounded =
        hit_something && hit.normal.y >= slope_cos;
    character.ground_normal =
        character.grounded ? hit.normal : glm::vec3(0.0f, 1.0f, 0.0f);
    character.ground_entity =
        character.grounded ? hit.entity : entt::null;

    glm::vec3 velocity = rb.GetLinearVelocity();

    // Whatever is underfoot may itself be moving. Working relative to it is
    // what lets a character stand on a hauled object without being dragged
    // off by it.
    glm::vec3 platform_velocity{0.0f};
    if (character.grounded && character.inherit_platform_velocity &&
        character.ground_entity != entt::null &&
        registry.valid(character.ground_entity) &&
        registry.any_of<RigidBodyComponent>(character.ground_entity)) {
      auto& ground_rb =
          registry.get<RigidBodyComponent>(character.ground_entity);
      if (ground_rb.HasBody()) {
        platform_velocity = ground_rb.GetLinearVelocity();
      }
    }

    glm::vec3 input = character.move_input;
    input.y = 0.0f;
    float input_length = glm::length(input);
    if (input_length > 1.0f) {
      input /= input_length;
    }

    glm::vec3 desired = platform_velocity + input * character.max_speed;

    // Vertical motion is left to gravity and the jump; only the horizontal
    // plane is steered.
    glm::vec3 horizontal_velocity(velocity.x, 0.0f, velocity.z);
    glm::vec3 desired_horizontal(desired.x, 0.0f, desired.z);

    float accel = character.grounded ? character.acceleration
                                     : character.air_acceleration;
    glm::vec3 delta_v = desired_horizontal - horizontal_velocity;
    float max_change = accel * delta_time;
    float needed = glm::length(delta_v);
    if (needed > max_change && needed > 0.0001f) {
      delta_v *= max_change / needed;
    }

    velocity.x += delta_v.x;
    velocity.z += delta_v.z;

    if (character.jump_requested && character.grounded) {
      velocity.y = platform_velocity.y + character.jump_speed;
      // Consumed here so a script can set it on any frame without having to
      // clear it, and without a held key producing a jump every frame.
      character.grounded = false;
    }
    character.jump_requested = false;

    rb.SetLinearVelocity(velocity);

    // Torque spring pulling the capsule's up axis back to world up. Skipped
    // when stiffness is zero, which is the setup for a body that locks its X
    // and Z rotation instead.
    if (character.upright_stiffness > 0.0f) {
      glm::quat rotation = math::EulerToQuat(tc.GetRotation());
      glm::vec3 up = rotation * glm::vec3(0.0f, 1.0f, 0.0f);
      glm::vec3 world_up(0.0f, 1.0f, 0.0f);

      // The axis to rotate about, and how far, both fall out of the cross
      // product between where up points and where it should point.
      glm::vec3 correction = glm::cross(up, world_up);
      glm::vec3 angular_velocity = rb.GetAngularVelocity();

      // Scaled by mass so the tuning stays put when the character's weight
      // changes. Both the torque that tips a body over and its inertia grow
      // with mass, so a fixed torque means stiffness has to be retuned for
      // every new mass; multiplying it through cancels the mass out and
      // leaves stiffness as an angular acceleration.
      float mass = rb.mass > 0.0f ? rb.mass : 1.0f;
      glm::vec3 torque =
          correction * character.upright_stiffness * mass -
          angular_velocity * character.upright_damping * mass;
      // Yaw is the player's to control, so damp only the tipping axes.
      torque.y = 0.0f;
      rb.AddTorque(torque);
    }
  }
}

}  // namespace wiesel
