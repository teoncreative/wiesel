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

#include <optional>
#include <span>
#include <string>

#include "animation/w_animation_controller.h"

namespace wiesel::editor {

// What a BlendField keeps between frames. Start over for another motion.
struct BlendFieldState {
  // The point that was clicked last.
  int selected = 0;
  // Where the weights are looked at, dragged around in the field.
  glm::vec2 test = {0.0f, 0.0f};

  // What is held: a point, the test position or nothing.
  int held = -1;
  // The part of the parameters that is shown. Stays while something is held.
  glm::vec2 center = {0.0f, 0.0f};
  glm::vec2 half_size = {1.0f, 1.0f};
};

// The points of a blended motion at the place their parameters have, to be
// dragged around: a line for MotionKind::Line and a plane for the others.
// `names` and `weights` go with the points, `live` is where the entity in the
// scene is. Returns true when a point was moved.
bool BlendField(const char* id, Motion& motion, BlendFieldState& state,
                std::span<const std::string> names,
                std::span<const float> weights,
                const std::optional<glm::vec2>& live);

}  // namespace wiesel::editor
