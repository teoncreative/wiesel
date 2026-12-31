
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

struct ShadowPipelinePushConstant;

class ShadowFeature : public RenderFeature {
 public:
  explicit ShadowFeature(std::shared_ptr<Renderer> renderer);

  const std::string& GetName() const override { return name_; }

  void SetupResources(RenderContext& ctx) override;
  void AddPasses(RenderGraph& graph, RenderResourceRegistry& registry,
                 RenderContext& ctx) override;

  std::shared_ptr<Pipeline> GetPipeline() const { return pipeline_; }

  std::shared_ptr<Pipeline> GetNoCullPipeline() const {
    return pipeline_no_cull_;
  }

  std::shared_ptr<Pipeline> GetOpaquePipeline() const {
    return pipeline_opaque_;
  }

  std::shared_ptr<Pipeline> GetOpaqueNoCullPipeline() const {
    return pipeline_opaque_no_cull_;
  }

 private:
  static inline std::string name_ = "Shadow";
  std::shared_ptr<Renderer> renderer_;
  std::shared_ptr<Pipeline> pipeline_;
  std::shared_ptr<Pipeline> pipeline_no_cull_;
  std::shared_ptr<Pipeline> pipeline_opaque_;
  std::shared_ptr<Pipeline> pipeline_opaque_no_cull_;
  std::shared_ptr<ShadowPipelinePushConstant> push_constant_;
  // The cascades. All cameras draw theirs into the same ones, since they are
  // done with them before the next camera starts.
  std::shared_ptr<AttachmentTexture> shadow_map_;
};

}  // namespace wiesel
