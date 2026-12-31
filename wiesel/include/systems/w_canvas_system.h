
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
#include <optional>
#include "rendering/w_camera.h"
#include "scene/w_scene.h"
#include "ui/w_canvas.h"

namespace wiesel {

// Where a canvas is on the screen.
struct CanvasPlace {
  ViewArea area;  // in pixels of the game view
  float scale = 1.0f;  // pixels per unit of the canvas

  // The size of the canvas in its own units, which its children are placed in.
  glm::vec2 Size() const { return area.size / scale; }

  glm::vec2 ToCanvas(const glm::vec2& pixel) const {
    return (pixel - area.position) / scale;
  }
};

class CanvasSystem {
 public:
  // Lays out all canvases for a game view of `screen_size` pixels.
  void Update(Scene& scene, glm::vec2 screen_size);

  // The canvas an entity belongs to, null when there is none.
  static entt::entity FindCanvas(const entt::registry& registry,
                                 entt::entity entity);
  // Where a canvas is on a game view of that size: over all of it, or over
  // what the camera it belongs to shows. None in the world, and none while its
  // camera is off, when it cannot be seen either.
  static std::optional<CanvasPlace> FindPlace(const entt::registry& registry,
                                              entt::entity canvas,
                                              const glm::vec2& screen_size);
  // A canvas that fills that area.
  static CanvasPlace PlaceIn(const entt::registry& registry,
                             entt::entity canvas, const ViewArea& area);

  void OnEvent(Event& event);

 private:
  static glm::vec2 ComputeAnchorOrigin(AnchorPreset anchor,
                                       glm::vec2 parent_size);
  void LayoutChildren(Scene& scene, entt::entity parent, glm::vec2 parent_pos,
                      glm::vec2 parent_size, const CanvasComponent* canvas,
                      int32_t& draw_order);
};
}  // namespace wiesel
