
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "rendering/features/w_geometry_feature.h"

#include <array>

#include "asset/w_asset_manager.h"
#include "rendering/w_mesh.h"
#include "rendering/w_mesh_instance_batcher.h"
#include "rendering/w_mesh_render_utils.h"
#include "rendering/w_mesh_renderer.h"
#include "rendering/w_pipeline.h"
#include "rendering/w_renderer.h"
#include "scene/w_scene.h"
#include "w_engine.h"

namespace wiesel {

namespace {

// The G-buffer's color targets, in the order of the outputs of
// geometry_shader.frag. Each is the pool texture "geometry.<name>" with its
// resolve "geometry.<name>_resolve", and later passes find the resolved
// image in the registry under `output`.
struct GBufferTarget {
  const char* name;
  const char* output;
  VkFormat format;
};

constexpr GBufferTarget kGBufferTargets[] = {
    {"view_pos", "GeoViewPos", VK_FORMAT_R32G32B32A32_SFLOAT},
    {"world_pos", "GeoWorldPos", VK_FORMAT_R32G32B32A32_SFLOAT},
    {"depth", "GeoDepth", VK_FORMAT_R32_SFLOAT},
    {"normal", "GeoNormal", VK_FORMAT_R8G8B8A8_UNORM},
    {"albedo", "GeoAlbedo", VK_FORMAT_R8G8B8A8_SRGB},
    {"material", "GeoMaterial", VK_FORMAT_R16G16B16A16_SFLOAT},
    {"entity_id", "GeoEntityId", VK_FORMAT_R32_UINT},
};

std::string PoolName(const GBufferTarget& target) {
  return std::string("geometry.") + target.name;
}

}  // namespace

GeometryFeature::GeometryFeature(std::shared_ptr<Renderer> renderer)
    : renderer_(std::move(renderer)) {
  auto vert = renderer_->CreateShader(
      {ShaderTypeVertex, ShaderLangGLSL, "main", ShaderSourceSource,
       "engine://shaders/geometry_shader.vert"});
  pipelines_ = std::make_unique<SurfacePipelineSet>(
      renderer_,
      ShaderProperties{ShaderTypeFragment, ShaderLangGLSL, "main",
                       ShaderSourceSource,
                       "engine://shaders/geometry_shader.frag"},
      [renderer = renderer_, vert](std::shared_ptr<Shader> frag,
                                   bool double_sided) {
        auto pipeline = std::make_shared<Pipeline>(
            PipelineProperties{renderer->options().msaa_mode,
                               double_sided ? CullModeNone : CullModeBack,
                               renderer->options().wireframe_enabled, false});
        pipeline->SetVertexData(Vertex3D::GetBindingDescription(),
                                Vertex3D::GetAttributeDescriptions());
        for (const GBufferTarget& target : kGBufferTargets) {
          pipeline->AddColorAttachment(target.format);
        }
        pipeline->SetDepthAttachment(renderer->FindDepthFormat());
        pipeline->AddInputLayout(renderer->GetDescriptorLayout("GeometryMesh"));
        pipeline->AddInputLayout(renderer->GetDescriptorLayout("Global"));
        pipeline->AddInputLayout(renderer->GetDescriptorLayout("Bone"));
        pipeline->AddShader(vert);
        pipeline->AddShader(std::move(frag));
        pipeline->Bake();
        return pipeline;
      });
}

void GeometryFeature::SetupResources(RenderContext& ctx) {
  PROFILE_ZONE_SCOPED();
  auto& pool = ctx.resources;
  auto& renderer = *renderer_;
  auto& camera = ctx.camera;
  uint32_t rw = static_cast<uint32_t>(ctx.viewport_size.x);
  uint32_t rh = static_cast<uint32_t>(ctx.viewport_size.y);
  SamplingMode msaa = renderer.options().msaa_mode;

  // G-buffer color attachments. Later passes read the resolves, which
  // without MSAA are the attachments themselves.
  for (const GBufferTarget& target : kGBufferTargets) {
    SetupColorTarget(pool, renderer, PoolName(target), ctx.viewport_size,
                     target.format, msaa);
  }
  pool.SetTexture("geometry.depth_stencil",
                  renderer.CreateAttachmentTexture(
                      {rw, rh, AttachmentTextureType::DepthStencil, 1,
                       renderer.FindDepthFormat(), msaa, true}));

  // Geometry output descriptor (6 bindings, one per resolved G-buffer image)
  auto geo_output_desc = std::make_shared<DescriptorSet>();
  geo_output_desc->SetLayout(renderer.GetDescriptorLayout("GeometryOutput"));
  geo_output_desc->AddCombinedImageSampler(
      0, pool.GetTexture("geometry.view_pos_resolve")->image_views_[0],
      renderer.GetDefaultNearestSampler());
  geo_output_desc->AddCombinedImageSampler(
      1, pool.GetTexture("geometry.world_pos_resolve")->image_views_[0],
      renderer.GetDefaultNearestSampler());
  geo_output_desc->AddCombinedImageSampler(
      2, pool.GetTexture("geometry.depth_resolve")->image_views_[0],
      renderer.GetDefaultNearestSampler());
  geo_output_desc->AddCombinedImageSampler(
      3, pool.GetTexture("geometry.normal_resolve")->image_views_[0],
      renderer.GetDefaultNearestSampler());
  geo_output_desc->AddCombinedImageSampler(
      4, pool.GetTexture("geometry.albedo_resolve")->image_views_[0],
      renderer.GetDefaultNearestSampler());
  geo_output_desc->AddCombinedImageSampler(
      5, pool.GetTexture("geometry.material_resolve")->image_views_[0],
      renderer.GetDefaultNearestSampler());
  geo_output_desc->Bake();
  pool.SetDescriptor("geometry.output", geo_output_desc);

  // Global descriptor for the camera
  pool.SetDescriptor("GlobalDescriptor",
                     renderer.CreateGlobalDescriptors(camera));
}

void GeometryFeature::AddPasses(RenderGraph& graph,
                                RenderResourceRegistry& registry,
                                RenderContext& ctx) {
  PROFILE_ZONE_SCOPED();
  auto& pool = ctx.resources;

  // The targets the pass draws to, in the order of the shader's outputs.
  std::array<RGColorTarget, std::size(kGBufferTargets)> targets;
  for (size_t i = 0; i < targets.size(); i++) {
    std::string name = PoolName(kGBufferTargets[i]);
    targets[i] =
        graph.ImportColor(kGBufferTargets[i].output, pool.GetTexture(name),
                          pool.GetTexture(name + "_resolve"));
  }
  RGResource geo_depth_stencil = graph.ImportTexture(
      "GeoDepthStencil", pool.GetTexture("geometry.depth_stencil"));

  // Capture stable pointers for the deferred lambda execution.
  // Scenes and Renderer are alive for the entire frame.
  MultiScene& scenes = ctx.scenes;
  auto renderer = renderer_;
  SurfacePipelineSet* pipelines = pipelines_.get();

  // Walks every enabled, opaque, unculled static mesh in the scene
  // once and forwards it to `callback` with what it resolved to.
  auto for_each_static = [&scenes, renderer](auto&& callback) {
    PROFILE_ZONE_SCOPED_N("for_each_static");
    const FrustumPlanes& frustum = renderer->GetCameraData()->planes;
    uint32_t visited = 0;
    scenes.ForEach<MeshRendererComponent, TransformComponent>(
        [&](Scene& scene, uint8_t scene_idx, entt::entity entity) {
          visited++;
          auto& mr = scene.GetComponent<MeshRendererComponent>(entity);
          if (!mr.enable_rendering || !mr.model_handle.IsValid()) {
            return;
          }
          Renderer::MeshDrawPrep prep;
          if (!renderer->PrepareMesh(mr, prep)) {
            return;
          }
          if (prep.transparent) {
            return;
          }
          auto& transform = scene.GetComponent<TransformComponent>(entity);
          if (FrustumCullMeshDirect(frustum, *prep.mesh,
                                    transform.GetTransformMatrix())) {
            return;
          }
          callback(mr, transform, prep, entity, scene_idx);
        });
    ZoneValue(visited);
  };

  // The same walk for skinned meshes, which draw one by one.
  auto for_each_skinned = [&scenes, renderer](auto&& callback) {
    const FrustumPlanes& frustum = renderer->GetCameraData()->planes;
    scenes.ForEach<SkinnedMeshRendererComponent, TransformComponent>(
        [&](Scene& scene, entt::entity entity) {
          auto& mr = scene.GetComponent<SkinnedMeshRendererComponent>(entity);
          if (!mr.enable_rendering || !mr.model_handle.IsValid()) {
            return;
          }
          Renderer::MeshDrawPrep prep;
          if (!renderer->PrepareMesh(mr, prep) || prep.transparent) {
            return;
          }
          const TransformComponent* draw_transform =
              &scene.GetComponent<TransformComponent>(entity);
          const SkeletalAnimRuntime* skel = nullptr;
          if (!ResolveSkeletonRoot(scene, mr, draw_transform, skel)) {
            return;
          }
          if (FrustumCullSkinned(frustum, skel, mr.model_handle,
                                 draw_transform->GetTransformMatrix())) {
            return;
          }
          callback(SkinnedMeshDraw{&mr, draw_transform, skel, entity}, prep);
        });
  };

  uint32_t geo =
      graph.AddPass("Geometry", [pipelines, renderer, &scenes, for_each_static,
                                 for_each_skinned](VkCommandBuffer cmd) {
        auto global_desc =
            renderer->GetCameraData()->resource_pool->GetDescriptor(
                "GlobalDescriptor");
        auto bone_desc = renderer->GetIdentityBoneDescriptor();

        MeshPassPhases phases;
        auto phase_for =
            [&](const std::shared_ptr<Material>& material) -> MeshPassPhase& {
          Pipeline* pipeline =
              pipelines->Get(material.get(), IsMaterialDoubleSided(material));
          return phases.try_emplace(pipeline, renderer.get()).first->second;
        };
        {
          PROFILE_ZONE_SCOPED_N("Collect meshes");
          for_each_static([&](MeshRendererComponent& mr,
                              const TransformComponent& transform,
                              Renderer::MeshDrawPrep& prep, entt::entity entity,
                              uint8_t scene_idx) {
            MatricesUniformData data = BuildInstanceData(
                mr, prep.material, transform, entity, scene_idx);
            phase_for(prep.material)
                .batcher.Add(prep.mesh, prep.material, prep.geometry_descriptor,
                             data);
          });
          for_each_skinned(
              [&](const SkinnedMeshDraw& draw, Renderer::MeshDrawPrep& prep) {
                phase_for(prep.material).skinned.push_back(draw);
              });
          ForEachParticleMeshBatch(
              scenes, *renderer,
              [&](ParticleMeshBatch& batch,
                  const Renderer::MeshDrawPrep& prep) {
                if (prep.transparent) {
                  return;
                }
                MeshPassPhase& phase = phase_for(prep.material);
                ForEachParticleMeshInstance(
                    batch, prep, [&](const MatricesUniformData& data) {
                      phase.batcher.Add(prep.mesh, prep.material,
                                        prep.geometry_descriptor, data);
                    });
              });
        }

        for (auto& [pipeline, phase] : phases) {
          PROFILE_ZONE_SCOPED_N("Geometry Pass Phase");
          pipeline->Bind(cmd);
          phase.batcher.Flush(cmd, pipeline, {global_desc, bone_desc});
          for (const SkinnedMeshDraw& draw : phase.skinned) {
            renderer->DrawSkinnedMeshRenderer(*draw.renderer, *draw.transform,
                                              draw.skeleton, false, false,
                                              draw.entity);
          }
        }
      });

  for (const RGColorTarget& target : targets) {
    graph.PassWritesColor(geo, target);
  }
  graph.PassWritesDepth(geo, geo_depth_stencil);
  graph.SetPassViewport(geo, ctx.viewport_size);
  graph.SetPassClearColor(geo, {0, 0, 0, 0});

  // Later passes read the resolved images.
  for (size_t i = 0; i < targets.size(); i++) {
    registry.Register(kGBufferTargets[i].output, targets[i].resolve);
  }
}

}  // namespace wiesel
