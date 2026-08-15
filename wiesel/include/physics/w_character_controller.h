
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

// Walk-around character driven by a dynamic rigid body rather than by Jolt's
// CharacterVirtual.
//
// The tradeoff: a dynamic body stands on moving platforms, gets shoved by
// heavy objects and can be knocked over for free, because it is a real body
// that friction and collisions already act on. What it does not give you is
// the precise, non-negotiable movement of a swept character; it can be pushed
// into places a kinematic controller would refuse to go, and steep-slope
// behavior is approximate.
//
// Requires a RigidBodyComponent set to Dynamic and a collider, normally a
// capsule.
//
// Every field above the runtime block is feel tuning and belongs in the
// game's data file, not in code.
struct CharacterControllerComponent : public IComponent {
  CharacterControllerComponent() = default;
  CharacterControllerComponent(const CharacterControllerComponent&) = default;

  // Top horizontal speed, in m/s.
  float max_speed = 5.0f;
  // How hard the body is pushed toward the speed it wants, in m/s^2. Higher
  // feels snappier and more arcade; lower feels heavier.
  float acceleration = 50.0f;
  // The same while airborne. Low values mean a jump commits you to its arc.
  float air_acceleration = 10.0f;
  // Upward speed applied on jump, in m/s.
  float jump_speed = 5.0f;

  // Torque spring that keeps the capsule upright. Zero stiffness disables it,
  // which is the right choice if the rigid body already locks X and Z
  // rotation instead.
  //
  // Applied as a torque scaled by the body's mass, so these numbers are
  // angular accelerations and do not need retuning when the character's
  // weight changes.
  //
  // The stiffness has to beat the angular acceleration gravity applies to a
  // tipping capsule, which is roughly gravity times the distance from the
  // contact to the centre of mass, divided by the squared radius of
  // gyration. For a human-sized capsule under this engine's default gravity
  // that floor is around 16; the default below sits comfortably above it so
  // a character rights itself rather than slowly keeling over.
  float upright_stiffness = 150.0f;
  float upright_damping = 25.0f;

  // How far below the capsule to look for ground. Too small and the character
  // flickers between grounded and airborne on bumps; too large and it thinks
  // it is standing while clearly in the air.
  float ground_check_distance = 0.25f;
  // Slopes steeper than this do not count as ground, so the character slides
  // rather than walking up them.
  float max_slope_degrees = 50.0f;

  // Carry the velocity of whatever is underfoot, so a character standing on a
  // hauled object moves with it instead of being left behind by friction
  // alone. This is the "standing on a moving rigidbody" requirement.
  bool inherit_platform_velocity = true;

  // Input for this frame, set by game code and consumed by the system.
  // Horizontal world-space direction; magnitude above 1 is clamped.
  glm::vec3 move_input{0.0f};
  bool jump_requested = false;

  // Runtime state. Read from game code; the system owns writing it.
  bool grounded = false;
  glm::vec3 ground_normal{0.0f, 1.0f, 0.0f};
  entt::entity ground_entity = entt::null;
};

}  // namespace wiesel
