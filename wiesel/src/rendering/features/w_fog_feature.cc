//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "rendering/features/w_fog_feature.h"

#include "rendering/w_pipeline.h"
#include "rendering/w_renderer.h"
#include "scene/w_scene.h"

namespace wiesel {

namespace {

struct FogQualityValues {
  float size;  // of the march, as a share of the scene
  uint32_t steps;
};

// By RendererOptions::fog_quality, from 1 on.
constexpr FogQualityValues kQualities[] = {{0.25f, 8}, {0.5f, 16}};

}  // namespace

FogFeature::FogFeature(std::shared_ptr<Renderer> renderer)
    : renderer_(std::move(renderer)) {
  layout_ = std::make_shared<DescriptorSetLayout>();
  layout_->AddBinding(VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
                      VK_SHADER_STAGE_FRAGMENT_BIT);
  layout_->Bake();
  buffer_ = renderer_->CreateUniformBuffer("Fog", sizeof(FogUniformData));
  fog_set_ = std::make_shared<DescriptorSet>();
  fog_set_->SetLayout(layout_);
  fog_set_->AddUniformBuffer(0, buffer_);
  fog_set_->Bake();

  auto geometry = renderer_->GetDescriptorLayout("GeometryOutput");
  auto global = renderer_->GetDescriptorLayout("Global");
  auto image = renderer_->GetDescriptorLayout("Present");
  auto ibl = renderer_->GetDescriptorLayout("IBL");
  march_pipelines_[0] =
      MakeFullscreenPipeline(*renderer_, "fog_march.frag", {},
                             {geometry, layout_, global}, {kSceneColorFormat});
  march_pipelines_[1] = MakeFullscreenPipeline(
      *renderer_, "fog_march.frag", {"USE_IBL"},
      {geometry, layout_, global, ibl}, {kSceneColorFormat});
  blur_pipelines_[0] = MakeFullscreenPipeline(
      *renderer_, "fog_blur.frag", {}, {geometry, image}, {kSceneColorFormat});
  blur_pipelines_[1] =
      MakeFullscreenPipeline(*renderer_, "fog_blur.frag", {"BLUR_VERTICAL"},
                             {geometry, image}, {kSceneColorFormat});
  apply_pipeline_ = MakeFullscreenPipeline(
      *renderer_, "fog_apply.frag", {}, {geometry, image}, {kSceneColorFormat});
}

bool FogFeature::IsEnabled(const RenderContext& ctx) const {
  const RendererOptions& options = ctx.renderer.options();
  // The debug views show what the fog would cover.
  return options.fog_quality > 0 && options.debug_cascades == 0;
}

// TOCHECK: run on a software driver only. Check the time it takes on a GPU,
// with many lamps, and that nothing flickers while the camera moves.
void FogFeature::AddPasses(RenderGraph& graph, RenderResourceRegistry& registry,
                           RenderContext& ctx) {
  PROFILE_ZONE_SCOPED_N("FogFeature::AddPasses");
  const SceneFog& fog = ctx.scenes.primary().GetFog();
  // Another camera in the same frame finds no time has passed.
  const float now = Time::GetTime();
  drift_ = AdvanceFogDrift(drift_, fog, now - last_time_);
  last_time_ = now;

  auto renderer = renderer_;
  const int quality =
      std::min<int>(renderer->options().fog_quality, std::size(kQualities));
  const FogQualityValues& values = kQualities[quality - 1];
  FogUniformData data;
  if (!BuildFogData(fog, CollectFogVolumes(ctx.scenes), ctx.camera.planes,
                    ctx.camera.inv_view_matrix[3], drift_, data)) {
    return;
  }
  data.steps = values.steps;
  WriteFog(data);

  auto* pool = &ctx.resources;
  const glm::vec2 full = ctx.viewport_size;
  const glm::vec2 small =
      glm::max(glm::floor(full * values.size), glm::vec2(1.0f));
  auto declare = [&graph](const char* name, glm::vec2 size) {
    return graph.DeclareTransient(
        RGTextureDesc{.name = name,
                      .width = static_cast<uint32_t>(size.x),
                      .height = static_cast<uint32_t>(size.y),
                      .format = kSceneColorFormat,
                      .samples = SamplingMode::DISABLED,
                      .type = AttachmentTextureType::Offscreen,
                      .layer_count = 1,
                      .sampled = true});
  };
  const RGResource marched = declare("fog.marched", small);
  const RGResource blurred[2] = {declare("fog.blur_h", small),
                                 declare("fog.blur_v", small)};
  const RGResource output = declare("fog.color", full);
  auto reads_geometry = [&graph, &registry](uint32_t pass) {
    for (const char* name : {"GeoViewPos", "GeoWorldPos", "GeoDepth",
                             "GeoNormal", "GeoAlbedo", "GeoMaterial"}) {
      graph.PassReadsTexture(pass, registry.Get(name));
    }
  };

  const bool use_ibl =
      pool->HasDescriptor("ibl.descriptor") && renderer->options().ibl_enabled;
  const uint32_t march = graph.AddPass(
      "Fog March", [this, renderer, pool, use_ibl](VkCommandBuffer) {
        const std::shared_ptr<Pipeline>& pipeline = march_pipelines_[use_ibl];
        auto geometry = pool->GetDescriptor("geometry.output");
        auto global = pool->GetDescriptor("GlobalDescriptor");
        pipeline->Bind();
        if (use_ibl) {
          renderer->DrawFullscreen(pipeline,
                                   {geometry, fog_set_, global,
                                    pool->GetDescriptor("ibl.descriptor")});
        } else {
          renderer->DrawFullscreen(pipeline, {geometry, fog_set_, global});
        }
      });
  reads_geometry(march);
  if (registry.Has("ShadowDepth")) {
    graph.PassReadsTexture(march, registry.Get("ShadowDepth"));
  }
  graph.PassWritesColor(march, marched);
  graph.SetPassViewport(march, small);
  graph.SetPassClearColor(march, {0, 0, 0, 0});

  // Passes that turn one picture of the fog into the next.
  auto add_step = [&](const char* name, std::shared_ptr<Pipeline> pipeline,
                      GraphInputs& input, RGResource from, RGResource to,
                      glm::vec2 size) {
    const uint32_t pass = graph.AddPass(
        name, [renderer, pool, pipeline, &input](VkCommandBuffer) {
          pipeline->Bind();
          renderer->DrawFullscreen(
              pipeline, {pool->GetDescriptor("geometry.output"), input.set()});
        });
    reads_geometry(pass);
    graph.PassReadsTexture(pass, from);
    graph.PassWritesColor(pass, to);
    graph.SetPassViewport(pass, size);
    graph.SetPassClearColor(pass, {0, 0, 0, 0});
    graph.SetPassResolveFn(
        pass, [this, renderer, pool, &input, from, output](RenderGraph& g) {
          auto layout = renderer->GetDescriptorLayout("Present");
          auto sampler = renderer->GetDefaultLinearSampler();
          input.Update(layout, sampler, {g.GetTexture(from)});
          output_.Update(layout, sampler, {g.GetTexture(output)});
          pool->SetDescriptor("fog.output", output_.set());
        });
  };
  add_step("Fog Blur H", blur_pipelines_[0], blur_inputs_[0], marched,
           blurred[0], small);
  add_step("Fog Blur V", blur_pipelines_[1], blur_inputs_[1], blurred[0],
           blurred[1], small);
  add_step("Fog Apply", apply_pipeline_, apply_input_, blurred[1], output,
           full);
  registry.Register("FogOut", output);
}

void FogFeature::WriteFog(const FogUniformData& data) const {
  VkMemoryBarrier2 barrier{};
  barrier.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
  VkDependencyInfo dependency{};
  dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
  dependency.memoryBarrierCount = 1;
  dependency.pMemoryBarriers = &barrier;

  // A camera drawn before this one still reads the same buffer.
  VkCommandBuffer cmd = renderer_->GetCommandBuffer().handle_;
  barrier.srcStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
  barrier.dstStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
  vkCmdPipelineBarrier2(cmd, &dependency);

  Renderer::RecordBufferWrite(cmd, buffer_->buffer_handle_, &data,
                              sizeof(data));

  barrier.srcStageMask = VK_PIPELINE_STAGE_2_COPY_BIT;
  barrier.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
  barrier.dstStageMask = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
  barrier.dstAccessMask = VK_ACCESS_2_UNIFORM_READ_BIT;
  vkCmdPipelineBarrier2(cmd, &dependency);
}

}  // namespace wiesel
