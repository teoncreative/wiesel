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

#include <glm/glm.hpp>
#include <span>
#include <vector>

namespace wiesel {

// One cross-section of a ribbon.
struct RibbonNode {
  glm::vec3 position{0.0f};  // world space
  float u = 0.0f;            // texture coordinate along the ribbon
  float half_width = 0.05f;
  glm::vec4 color{1.0f};
};

// As the particle trail shader reads it.
struct RibbonVertex {
  glm::vec4 position;
  glm::vec4 color;
  glm::vec4 uv;  // xy: along, across
};

// Appends a ribbon through `nodes` that turns its flat side to `eye`, as a
// triangle list of six vertices per segment. Fewer than two nodes add
// nothing. Particle trails and line renderers both draw through this.
void AppendRibbon(std::span<const RibbonNode> nodes, const glm::vec3& eye,
                  std::vector<RibbonVertex>& out);

}  // namespace wiesel
