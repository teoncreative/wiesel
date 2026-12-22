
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

class GeometryFeature : public RenderFeature {
 public:
  explicit GeometryFeature(std::shared_ptr<Renderer> renderer);

  const std::string& GetName() const override { return name_; }

  void SetupResources(RenderContext& ctx) override;
  void AddPasses(RenderGraph& graph, RenderResourceRegistry& registry,
                 RenderContext& ctx) override;

 private:
  static inline std::string name_ = "Geometry";
  std::shared_ptr<Renderer> renderer_;
  std::unique_ptr<SurfacePipelineSet> pipelines_;
};

}  // namespace wiesel
