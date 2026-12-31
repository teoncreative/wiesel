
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

namespace wiesel {

struct CanvasWorldPushConstant {
  glm::mat4 model_matrix;
  glm::vec2 canvas_size;
  glm::vec2 world_size;
};

// Draws the canvases that stand in the world. The ones on the screen lie over
// all cameras at once and are drawn by ScreenCompositor; the editor's views of
// the scene show them here, standing at their entity with a border.
class CanvasFeature : public RenderFeature {
 public:
  explicit CanvasFeature(std::shared_ptr<Renderer> renderer);

  const std::string& GetName() const override { return name_; }

  void SetupResources(RenderContext& /*ctx*/) override {}
  void AddPasses(RenderGraph& graph, RenderResourceRegistry& registry,
                 RenderContext& ctx) override;

 private:
  static inline std::string name_ = "Canvas";
  std::shared_ptr<Renderer> renderer_;
  std::shared_ptr<Pipeline> canvas_pipeline_;
  std::shared_ptr<CanvasWorldPushConstant> push_constant_;
  std::shared_ptr<Pipeline> composite_pipeline_;
};

}  // namespace wiesel
