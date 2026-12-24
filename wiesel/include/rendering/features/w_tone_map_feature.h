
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

struct ToneMapPushConstants {
  float exposure;
  // Debug views show their numbers as they are.
  int raw;
};

class AttachmentTexture;
class DescriptorSet;

// Turns the linear light of the scene into the colors of the screen.
class ToneMapFeature : public RenderFeature {
 public:
  explicit ToneMapFeature(std::shared_ptr<Renderer> renderer);

  const std::string& GetName() const override { return name_; }

  void SetupResources(RenderContext& /*ctx*/) override {}
  void AddPasses(RenderGraph& graph, RenderResourceRegistry& registry,
                 RenderContext& ctx) override;

 private:
  static inline std::string name_ = "ToneMap";
  std::shared_ptr<Renderer> renderer_;
  std::shared_ptr<Pipeline> pipeline_;
  std::shared_ptr<ToneMapPushConstants> push_constants_;

  std::shared_ptr<DescriptorSet> input_desc_;
  std::shared_ptr<DescriptorSet> output_desc_;
  AttachmentTexture* output_key_ = nullptr;
  AttachmentTexture* input_key_ = nullptr;
};

}  // namespace wiesel
