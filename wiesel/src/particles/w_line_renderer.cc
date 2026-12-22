//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//
#include "particles/w_line_renderer.h"

namespace wiesel {

void BuildLineRibbon(const LineRendererComponent& line,
                     const glm::mat4& to_world,
                     std::vector<RibbonNode>& nodes) {
  nodes.clear();
  size_t count = line.points.size() + (line.loop ? 1 : 0);
  if (line.points.size() < 2) {
    return;
  }

  // Positions first, with u holding the distance along the line so far.
  float length = 0.0f;
  for (size_t i = 0; i < count; i++) {
    glm::vec3 position = line.points[i % line.points.size()];
    if (!line.world_space) {
      position = glm::vec3(to_world * glm::vec4(position, 1.0f));
    }
    if (!nodes.empty()) {
      float step = glm::distance(nodes.back().position, position);
      if (step < 1e-6f) {
        continue;
      }
      length += step;
    }
    RibbonNode& node = nodes.emplace_back();
    node.position = position;
    node.u = length;
  }
  if (nodes.size() < 2) {
    nodes.clear();
    return;
  }

  for (RibbonNode& node : nodes) {
    float along = node.u / length;
    node.half_width =
        line.width * line.width_over_length.Evaluate(along) * 0.5f;
    node.color = line.tint * line.color_over_length.Evaluate(along);
    node.u = line.texture_tiling > 0.0f ? node.u / line.texture_tiling : along;
  }
}

}  // namespace wiesel
