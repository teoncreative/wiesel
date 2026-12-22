//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//
#include "particles/w_ribbon.h"

namespace wiesel {

void AppendRibbon(std::span<const RibbonNode> nodes, const glm::vec3& eye,
                  std::vector<RibbonVertex>& out) {
  size_t count = nodes.size();
  if (count < 2) {
    return;
  }

  // Two corners per node, pushed sideways from the direction the ribbon
  // runs in there. Where that is undefined the last good side carries on.
  std::vector<RibbonVertex> corners(count * 2);
  glm::vec3 last_side{1.0f, 0.0f, 0.0f};
  for (size_t n = 0; n < count; n++) {
    const RibbonNode& node = nodes[n];
    const glm::vec3& before = nodes[n == 0 ? 0 : n - 1].position;
    const glm::vec3& after = nodes[n + 1 < count ? n + 1 : n].position;
    glm::vec3 side = glm::cross(before - after, eye - node.position);
    float length = glm::length(side);
    if (length > 1e-6f) {
      last_side = side / length;
    }
    for (int across = 0; across < 2; across++) {
      RibbonVertex& corner = corners[n * 2 + across];
      float offset = across == 0 ? -node.half_width : node.half_width;
      corner.position = glm::vec4(node.position + last_side * offset, 1.0f);
      corner.color = node.color;
      corner.uv = glm::vec4(node.u, static_cast<float>(across), 0.0f, 0.0f);
    }
  }

  out.reserve(out.size() + (count - 1) * 6);
  for (size_t n = 0; n + 1 < count; n++) {
    const RibbonVertex& a = corners[n * 2];
    const RibbonVertex& b = corners[n * 2 + 1];
    const RibbonVertex& c = corners[(n + 1) * 2 + 1];
    const RibbonVertex& d = corners[(n + 1) * 2];
    out.push_back(a);
    out.push_back(b);
    out.push_back(c);
    out.push_back(c);
    out.push_back(d);
    out.push_back(a);
  }
}

}  // namespace wiesel
