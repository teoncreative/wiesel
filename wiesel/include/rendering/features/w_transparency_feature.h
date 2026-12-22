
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
#include "rendering/w_surface_shader.h"

namespace wiesel {

class TransparencyFeature : public RenderFeature {
 public:
  explicit TransparencyFeature(std::shared_ptr<Renderer> renderer);

  const std::string& GetName() const override { return name_; }

  void SetupResources(RenderContext& ctx) override;
  void AddPasses(RenderGraph& graph, RenderResourceRegistry& registry,
                 RenderContext& ctx) override;

 private:
  static inline std::string name_ = "Transparency";
  std::shared_ptr<Renderer> renderer_;
  // The pipelines for a frame with or without image based lighting, and
  // with or without the glow target of selective bloom. The four differ in
  // their shader defines and in what they are bound with and write to. One
  // that is never drawn with is never built.
  SurfacePipelineSet* GetPipelines(bool ibl, bool glow);

  // The sample count of the depth buffer the pass tests against. A change
  // of the MSAA mode rebuilds the features, so reading it once is enough.
  SamplingMode msaa_;
  std::shared_ptr<Shader> vertex_shader_;
  std::array<std::unique_ptr<SurfacePipelineSet>, 4> pipelines_;
};

}  // namespace wiesel
