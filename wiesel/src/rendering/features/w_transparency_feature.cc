
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "rendering/features/w_transparency_feature.h"
#include "rendering/w_mesh.h"
#include "rendering/w_mesh_instance_batcher.h"
#include "rendering/w_mesh_render_utils.h"
#include "rendering/w_mesh_renderer.h"
#include "rendering/w_pipeline.h"
#include "rendering/w_renderer.h"
#include "scene/w_scene.h"

namespace wiesel {

TransparencyFeature::TransparencyFeature(std::shared_ptr<Renderer> renderer)
    : renderer_(std::move(renderer)), msaa_(renderer_->options().msaa_mode) {
  vertex_shader_ = renderer_->CreateShader(
      {ShaderTypeVertex, ShaderLangGLSL, "main", ShaderSourceSource,
       "engine://shaders/geometry_shader.vert"});
  // The two a frame without selective bloom draws with.
  GetPipelines(false, false);
  GetPipelines(true, false);
}

SurfacePipelineSet* TransparencyFeature::GetPipelines(bool ibl, bool glow) {
  std::unique_ptr<SurfacePipelineSet>& set =
      pipelines_[(ibl ? 1 : 0) | (glow ? 2 : 0)];
  if (set) {
    return set.get();
  }

  ShaderProperties fragment{ShaderTypeFragment, ShaderLangGLSL, "main",
                            ShaderSourceSource,
                            "engine://shaders/transparency_shader.frag"};
  if (ibl) {
    fragment.defines.push_back("USE_IBL");
  }
  if (glow) {
    fragment.defines.push_back("USE_GLOW_TARGET");
  }
  // Pipeline: alpha blend on, depth test on, depth write off, no culling.
  // The IBL variant adds the irradiance/prefilter/brdfLUT samplers, the glow
  // variant a second color target blended like the first.
  set = std::make_unique<SurfacePipelineSet>(
      renderer_, std::move(fragment),
      [renderer = renderer_, vert = vertex_shader_, msaa = msaa_, ibl, glow](
          std::shared_ptr<Shader> frag, bool) {
        auto pipeline = std::make_shared<Pipeline>(
            PipelineProperties{msaa, CullModeNone, false, true, true, false});
        pipeline->SetVertexData(Vertex3D::GetBindingDescription(),
                                Vertex3D::GetAttributeDescriptions());
        pipeline->AddColorAttachment(renderer->GetSwapChainImageFormat());
        if (glow) {
          pipeline->AddColorAttachment(renderer->GetSwapChainImageFormat());
        }
        pipeline->SetDepthAttachment(renderer->FindDepthFormat());
        pipeline->AddInputLayout(renderer->GetDescriptorLayout("GeometryMesh"));
        pipeline->AddInputLayout(renderer->GetDescriptorLayout("Global"));
        pipeline->AddInputLayout(renderer->GetDescriptorLayout("Bone"));
        if (ibl) {
          pipeline->AddInputLayout(renderer->GetDescriptorLayout("IBL"));
        }
        pipeline->AddShader(vert);
        pipeline->AddShader(std::move(frag));
        pipeline->Bake();
        return pipeline;
      });
  return set.get();
}

void TransparencyFeature::SetupResources(RenderContext& ctx) {
  PROFILE_ZONE_SCOPED_N("TransparencyFeature::SetupResources");
  SetupColorLayer(ctx.resources, *renderer_, "transparency", ctx.viewport_size,
                  msaa_);
}

void TransparencyFeature::AddPasses(RenderGraph& graph,
                                    RenderResourceRegistry& registry,
                                    RenderContext& ctx) {
  PROFILE_ZONE_SCOPED_N("TransparencyFeature::AddPasses");
  auto* pool = &ctx.resources;
  auto renderer = renderer_;
  MultiScene& scenes = ctx.scenes;

  // TOCHECK: under MSAA the pass has not been drawn. Check each MSAA level
  // with validation on, a transparent mesh in front of and behind opaque
  // geometry, switching MSAA while running, and selective bloom with MSAA on.
  RGColorTarget color = graph.ImportColor(
      "TransparencyColor", pool->GetTexture("transparency.color"),
      pool->GetTexture("transparency.color_resolve"));
  RGResource transparency_depth = graph.ImportTexture(
      "TransparencyDepth", pool->GetTexture("geometry.depth_stencil"));

  RGResource lighting_out = registry.Get("LightingOut");

  bool use_ibl =
      pool->HasDescriptor("ibl.descriptor") && renderer_->options().ibl_enabled;

  // With selective bloom a second target takes what each surface sends to
  // bloom. Off, the pass is exactly what it was.
  // TOCHECK: not run on a GPU. Of two transparent meshes only the one whose
  // surface shader sets glow should get a halo, it should lose it behind a
  // wall, and particles in front should cover it.
  bool write_glow = renderer_->options().SelectiveBloom();
  RGColorTarget glow;
  if (write_glow) {
    glow = graph.DeclareTransientColor(
        "transparency.glow", static_cast<uint32_t>(ctx.viewport_size.x),
        static_cast<uint32_t>(ctx.viewport_size.y),
        renderer_->GetSwapChainImageFormat(), msaa_);
  }
  SurfacePipelineSet* pipelines = GetPipelines(use_ibl, write_glow);
  auto ibl_desc = use_ibl ? pool->GetDescriptor("ibl.descriptor") : nullptr;

  uint32_t pass = graph.AddPass(
      "Transparency",
      [pipelines, &scenes, renderer, ibl_desc](VkCommandBuffer cmd) {
        auto global_desc =
            renderer->GetCameraData()->resource_pool->GetDescriptor(
                "GlobalDescriptor");
        auto bone_desc = renderer->GetIdentityBoneDescriptor();

        // Nothing is culled by facing here, so a pipeline has one variant.
        MeshPassPhases phases;
        auto phase_for =
            [&](const std::shared_ptr<Material>& material) -> MeshPassPhase& {
          Pipeline* pipeline = pipelines->Get(material.get(), false);
          return phases.try_emplace(pipeline, renderer.get()).first->second;
        };

        scenes.ForEach<MeshRendererComponent, TransformComponent>(
            [&](Scene& scene, uint8_t scene_idx, entt::entity entity) {
              auto& mr = scene.GetComponent<MeshRendererComponent>(entity);
              if (!mr.enable_rendering || !mr.model_handle.IsValid()) {
                return;
              }
              Renderer::MeshDrawPrep prep;
              if (!renderer->PrepareMesh(mr, prep)) {
                return;
              }
              if (!prep.transparent) {
                return;
              }
              auto& transform = scene.GetComponent<TransformComponent>(entity);
              MatricesUniformData data = BuildInstanceData(
                  mr, prep.material, transform, entity, scene_idx);
              phase_for(prep.material)
                  .batcher.Add(prep.mesh, prep.material,
                               prep.geometry_descriptor, data);
            });

        scenes.ForEach<SkinnedMeshRendererComponent, TransformComponent>(
            [&](Scene& scene, entt::entity entity) {
              auto& mr =
                  scene.GetComponent<SkinnedMeshRendererComponent>(entity);
              if (!mr.enable_rendering || !mr.model_handle.IsValid()) {
                return;
              }
              Renderer::MeshDrawPrep prep;
              if (!renderer->PrepareMesh(mr, prep) || !prep.transparent) {
                return;
              }
              const TransformComponent* draw_transform =
                  &scene.GetComponent<TransformComponent>(entity);
              const SkeletalAnimRuntime* skel = nullptr;
              ResolveSkeletonRoot(scene, mr, draw_transform, skel);
              phase_for(prep.material)
                  .skinned.push_back({&mr, draw_transform, skel, entity});
            });

        ForEachParticleMeshBatch(
            scenes, *renderer,
            [&](ParticleMeshBatch& batch, const Renderer::MeshDrawPrep& prep) {
              if (!prep.transparent) {
                return;
              }
              MeshPassPhase& phase = phase_for(prep.material);
              ForEachParticleMeshInstance(
                  batch, prep, [&](const MatricesUniformData& data) {
                    phase.batcher.Add(prep.mesh, prep.material,
                                      prep.geometry_descriptor, data);
                  });
            });

        for (auto& [pipeline, phase] : phases) {
          pipeline->Bind(cmd);
          phase.batcher.Flush(cmd, pipeline, global_desc, bone_desc, ibl_desc);
          for (const SkinnedMeshDraw& draw : phase.skinned) {
            renderer->DrawSkinnedMeshRenderer(*draw.renderer, *draw.transform,
                                              draw.skeleton, false, true,
                                              draw.entity, ibl_desc);
          }
        }
      });

  // Color first: the order here is the order of the shader's outputs.
  graph.PassWritesColor(pass, color);
  if (write_glow) {
    graph.PassWritesColor(pass, glow);
  }
  graph.PassWritesDepthLoad(pass, transparency_depth);
  if (lighting_out.IsValid()) {
    graph.PassReadsTexture(pass, lighting_out);
  }
  graph.SetPassViewport(pass, ctx.viewport_size);
  graph.SetPassClearColor(pass, {0, 0, 0, 0});

  registry.Register("TransparencyOut", color.resolve);
  if (write_glow) {
    registry.Register("TransparencyGlow", glow.resolve);
  }
}

}  // namespace wiesel
