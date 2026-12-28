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

#include "animation/w_animation_controller.h"
#include "animation/w_pose.h"
#include "w_pch.h"

namespace wiesel {

using AnimParams = std::map<std::string, AnimParam>;

// Hands out a parameter as a number, or the second value for one that is not
// there or has no name.
using NumberSource = std::function<float(const std::string&, float)>;

float NumberOf(const AnimParams& parameters, const std::string& name,
               float fallback);

// A place in the space of the model a script wants a bone to be at.
struct ReachTarget {
  std::string name;  // of the constraint, or of a bone without one
  glm::vec3 position = glm::vec3(0.0f);
  std::optional<glm::quat> rotation;
  float weight = 1.0f;
};

// Bends the two bones above `end` so that it gets to `target`, or as close
// as they are long. `pole` as in ReachConstraint.
void SolveLimb(ModelPose& pose, int32_t end, glm::vec3 target, glm::vec3 pole);

// Applies the constraints of a controller, null for none, and then the
// targets that belong to none of them. `rest` is the neutral stance. Cloth
// needs time and is left to ClothSimulation.
void ApplyConstraints(const NodeHierarchy& hierarchy, const LocalPose& rest,
                      const AnimationController* controller,
                      const NumberSource& number,
                      std::span<const ReachTarget> targets, LocalPose& pose);

}  // namespace wiesel
