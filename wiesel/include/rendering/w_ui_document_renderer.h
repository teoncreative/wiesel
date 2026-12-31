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

#include "rendering/w_render_feature.h"
#include "w_pch.h"

namespace wiesel {

// Matches ElementData in canvas_shader.vert and canvas_world.vert.
struct alignas(16) CanvasElementUniformData {
  alignas(8) glm::vec2 position;
  alignas(8) glm::vec2 size;
  alignas(16) glm::vec4 color;
  alignas(16) glm::vec4 uv_rect;
  uint32_t entity_id;
  float premultiplied;  // 1.0 = already premultiplied alpha, 0.0 = standard
  float _pad[2];
};

// A UI document that can be seen, and the canvas it lies on.
struct CanvasDocument {
  Scene* scene;
  entt::entity entity;
  entt::entity canvas;
  int32_t draw_order;
};

// Draws UI documents into textures of their own, which the canvases show: the
// ones on the screen in ScreenCompositor, the ones in the world and the
// editor's previews in CanvasFeature.
class UIDocumentRenderer {
 public:
  explicit UIDocumentRenderer(std::shared_ptr<Renderer> renderer);

  // Every document that is on a visible canvas of a game view of that size,
  // or on any canvas when `all_canvases` is set. Once per view, after the
  // layout and before the cameras.
  void Render(MultiScene& scenes, const glm::vec2& view_size,
              bool all_canvases);

  // The documents that have a texture and that `wanted` takes by their canvas,
  // from back to front.
  static std::vector<CanvasDocument> Collect(
      MultiScene& scenes,
      const std::function<bool(Scene&, entt::entity canvas)>& wanted);

  // Lets a pass sample the textures of the documents.
  static void Read(RenderGraph& graph, uint32_t pass,
                   const std::vector<CanvasDocument>& documents);

 private:
  // Brings the texture and the content of a document up to date. `scale` is
  // how many pixels a unit of its canvas takes.
  void Prepare(Scene& scene, entt::entity entity, float scale);

  std::shared_ptr<Renderer> renderer_;
  std::unique_ptr<RenderGraph> graph_;
};

}  // namespace wiesel
