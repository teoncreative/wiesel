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

#include "rendering/w_camera.h"
#include "rendering/w_render_feature.h"
#include "w_pch.h"

namespace wiesel {

struct CanvasScreenPushConstant;

// Makes the picture of the game: what each camera sees in its part of the
// view, and the canvases of the screen once over all of them. Where no camera
// looks it stays transparent.
class ScreenCompositor {
 public:
  explicit ScreenCompositor(std::shared_ptr<Renderer> renderer);

  // Starts a picture of `size` pixels.
  void Begin(const glm::vec2& size);
  // The "PipelineOutput" of a camera, once its graph has run.
  void AddView(CameraResourcePool& camera, const ViewArea& area);
  // After UIDocumentRenderer::Render.
  void Finish(MultiScene& scenes);

  // Ready to be sampled. Null before the first picture.
  const std::shared_ptr<AttachmentTexture>& picture() const {
    return picture_;
  }

  const std::shared_ptr<DescriptorSet>& descriptor() const {
    return output_.set();
  }

 private:
  struct View {
    std::shared_ptr<AttachmentTexture> picture;
    std::shared_ptr<DescriptorSet> descriptor;
    ViewArea area;
  };

  std::shared_ptr<Renderer> renderer_;
  std::shared_ptr<Pipeline> view_pipeline_;
  std::shared_ptr<Pipeline> canvas_pipeline_;
  std::shared_ptr<CanvasScreenPushConstant> canvas_push_;
  std::unique_ptr<RenderGraph> graph_;
  glm::vec2 size_{0.0f};
  std::vector<View> views_;
  std::shared_ptr<AttachmentTexture> picture_;
  GraphInputs output_;
};

}  // namespace wiesel
