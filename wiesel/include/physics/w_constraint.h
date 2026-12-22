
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

#include <urkern/uuid.h>

#include "scene/w_components.h"

namespace wiesel {

enum class ConstraintType : uint8_t {
  // Welds the two bodies together. No degrees of freedom.
  Fixed = 0,
  // Holds two anchor points together, leaving rotation free. A ball joint.
  Point = 1,
  // Holds two anchor points a set distance apart. Chain these to build a
  // rope. Soft limits turn it into a spring.
  Distance = 2,
  // Rotation about one axis, optionally angle limited. A door or a lever.
  Hinge = 3,
  // Translation along one axis, optionally range limited. A piston.
  Slider = 4,
};

// A constraint between this entity's body and another. One per entity; for
// several constraints on one object, put each on a child entity.
//
// Both bodies must exist before the constraint can be built, so a constraint
// referencing an entity that has not spawned yet stays pending rather than
// failing. It is also rebuilt whenever either body is recreated, since a Jolt
// constraint holds body pointers that do not survive that.
struct ConstraintComponent : public IComponent {
  ConstraintComponent() = default;
  ConstraintComponent(const ConstraintComponent&) = default;

  ConstraintType type = ConstraintType::Point;

  // The other body. A default (all-zero) UUID means the world instead of an
  // entity, which is how one end of a rope gets pinned to a fixed point.
  urkern::UUID target;

  // Anchor points, in the local space of each entity. Converted to world at
  // build time, so authoring them does not depend on where the bodies happen
  // to be when the scene loads.
  glm::vec3 anchor_a{0.0f};
  glm::vec3 anchor_b{0.0f};

  // Distance only. The range the anchors are kept between. Negative means
  // "whatever distance they start at", which is Jolt's own default.
  float min_distance = -1.0f;
  float max_distance = -1.0f;

  // Hinge and slider. Axis in body A's local space.
  glm::vec3 axis{0.0f, 1.0f, 0.0f};
  // Hinge: rotation limits in degrees, within [-180, 180].
  // Slider: translation limits along the axis, in meters.
  float limit_min = -180.0f;
  float limit_max = 180.0f;

  // Soft limits, for distance, hinge and slider. A frequency of zero leaves
  // the limit hard, which is Jolt's default. Non-zero makes the constraint
  // behave as a spring: frequency is the oscillation rate in Hz, damping is a
  // ratio where 0 is undamped and 1 is critically damped.
  float spring_frequency = 0.0f;
  float spring_damping = 0.0f;

  // Force in newtons at which the constraint gives way, after which it is
  // removed and `broken` latches. Zero or less never breaks.
  float break_force = 0.0f;

  bool enabled = true;

  // Runtime only.
  // Set to true when a field changes that needs the constraint rebuilt.
  bool needs_rebuild = true;
  // Latched once break_force was exceeded. Clear it to allow a rebuild.
  bool broken = false;
  // The live JPH::Constraint, or null while pending. Kept so the few settings
  // Jolt lets you change in place do not have to go through a rebuild.
  void* constraint_ptr = nullptr;

  // Changes the distance range on a live Distance constraint without a
  // rebuild. A winch reeling in a rope changes this every frame, and a rebuild
  // per frame would both cost twenty constraint constructions and throw away
  // the solver state that keeps the rope steady.
  //
  // Falls back to marking the constraint dirty when there is nothing live yet,
  // so the values still take effect once it is built.
  void SetDistanceRuntime(float min, float max);

  // Moves anchor B onto anchor A as the two entities stand now, so the
  // constraint starts at rest. With the anchors apart, every type but
  // Distance pulls the bodies until they meet. `target` is null for the world.
  void MeetAnchors(const TransformComponent& own,
                   const TransformComponent* target);

  // Puts anchor B where the type wants it by default, as the two entities
  // stand now. For authoring: call it when the target or the type changes,
  // since anchor B is measured in the target's local space and in the world
  // without one, and a value from before means something else after.
  // Distance is meant to span a gap, so with a target its anchor B goes to
  // the target's origin. Everything else gets MeetAnchors.
  void ResetAnchorB(const TransformComponent& own,
                    const TransformComponent* target);
};

// A constraint anchor, authored in an entity's local space, as a world point.
// Scale counts, the same as it does for the collider: an anchor at (0.5, 0, 0)
// on a unit cube sits on the face whatever the cube is scaled to.
glm::vec3 ConstraintAnchorToWorld(const TransformComponent& transform,
                                  const glm::vec3& anchor);
// The local anchor that sits at `world_point`.
glm::vec3 ConstraintAnchorToLocal(const TransformComponent& transform,
                                  const glm::vec3& world_point);

}  // namespace wiesel
