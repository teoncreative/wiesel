//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "rendering/w_screen_compositor.h"

#include "rendering/w_pipeline.h"
#include "rendering/w_renderer.h"
#include "rendering/w_ui_document_renderer.h"
#include "scene/w_scene.h"
#include "systems/w_canvas_system.h"
#include "ui/w_ui_document.h"

namespace wiesel {

struct CanvasScreenPushConstant {
  glm::vec2 screen_size;  // in units of the canvas
};

ScreenCompositor::ScreenCompositor(std::shared_ptr<Renderer> renderer)
    : renderer_(std::move(renderer)),
      canvas_push_(std::make_shared<CanvasScreenPushConstant>()),
      graph_(std::make_unique<RenderGraph>(*renderer_)) {
  auto make_pipeline = [this](const char* vertex, const char* fragment,
                              const char* layout) {
    auto pipeline = std::make_shared<Pipeline>(PipelineProperties{
        SamplingMode::DISABLED, CullModeNone, false, true, false, false});
    pipeline->AddColorAttachment(renderer_->GetSwapChainImageFormat());
    pipeline->AddInputLayout(renderer_->GetDescriptorLayout(layout));
    pipeline->AddShader(
        renderer_->CreateShader({ShaderTypeVertex, ShaderLangGLSL, "main",
                                 ShaderSourceSource, vertex}));
    pipeline->AddShader(
        renderer_->CreateShader({ShaderTypeFragment, ShaderLangGLSL, "main",
                                 ShaderSourceSource, fragment}));
    return pipeline;
  };
  view_pipeline_ = make_pipeline("engine://shaders/fullscreen_shader.vert",
                                 "engine://shaders/quad_shader.frag",
                                 "Present");
  view_pipeline_->Bake();
  canvas_pipeline_ = make_pipeline("engine://shaders/canvas_shader.vert",
                                   "engine://shaders/canvas_image.frag",
                                   "CanvasElement");
  canvas_pipeline_->AddPushConstant(canvas_push_, VK_SHADER_STAGE_VERTEX_BIT);
  canvas_pipeline_->Bake();
}

void ScreenCompositor::Begin(const glm::vec2& size) {
  size_ = glm::max(glm::round(size), glm::vec2(1.0f));
  views_.clear();
}

void ScreenCompositor::AddView(CameraResourcePool& camera,
                               const ViewArea& area) {
  views_.push_back({camera.GetTexture("PipelineOutput"),
                    camera.GetDescriptor("PipelineOutputDescriptor"), area});
}

void ScreenCompositor::Finish(MultiScene& scenes) {
  PROFILE_ZONE_SCOPED_N("ScreenCompositor::Finish");
  const uint32_t width = static_cast<uint32_t>(size_.x);
  const uint32_t height = static_cast<uint32_t>(size_.y);
  if (!picture_ || picture_->width_ != width || picture_->height_ != height ||
      picture_->format_ != renderer_->GetSwapChainImageFormat()) {
    picture_ = renderer_->CreateAttachmentTexture(
        {width, height, AttachmentTextureType::Offscreen, 1,
         renderer_->GetSwapChainImageFormat(), SamplingMode::DISABLED, true});
    output_.Update(renderer_->GetDescriptorLayout("Present"),
                   renderer_->GetDefaultLinearSampler(), {picture_});
  }

  std::vector<CanvasDocument> documents = UIDocumentRenderer::Collect(
      scenes, [this](Scene& scene, entt::entity canvas) {
        return CanvasSystem::FindPlace(scene.GetRegistry(), canvas, size_)
            .has_value();
      });

  graph_->Clear();
  const uint32_t pass =
      graph_->AddPass("Screen", [this, documents](VkCommandBuffer cmd) {
        view_pipeline_->Bind(cmd);
        for (const View& view : views_) {
          renderer_->SetViewport(view.area.position, view.area.size, cmd);
          renderer_->DrawFullscreen(view_pipeline_, {view.descriptor}, cmd);
        }
        for (const CanvasDocument& document : documents) {
          const CanvasPlace place = *CanvasSystem::FindPlace(
              document.scene->GetRegistry(), document.canvas, size_);
          renderer_->SetViewport(place.area.position, place.area.size, cmd);
          canvas_push_->screen_size = place.Size();
          canvas_pipeline_->Bind(cmd);
          renderer_->DrawCanvasElement(
              document.scene->GetComponent<UIDocumentRuntime>(document.entity)
                  .offscreen_descriptor,
              cmd);
        }
      });
  for (const View& view : views_) {
    graph_->PassReadsTexture(pass,
                             graph_->ImportTexture("View", view.picture));
  }
  UIDocumentRenderer::Read(*graph_, pass, documents);
  graph_->PassWritesColor(pass, graph_->ImportTexture("Screen", picture_));
  graph_->SetPassViewport(pass, size_);
  graph_->SetPassClearColor(pass, {0, 0, 0, 0});
  graph_->Compile();
  graph_->Execute(renderer_->GetCommandBuffer().handle_);
  renderer_->MakeReadable(*picture_);
  views_.clear();
}

}  // namespace wiesel
