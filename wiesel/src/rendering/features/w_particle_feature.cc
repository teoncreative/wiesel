//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "rendering/features/w_particle_feature.h"

#include <algorithm>
#include <numeric>

#include "asset/w_asset_manager.h"
#include "particles/w_line_renderer.h"
#include "particles/w_particle_component.h"
#include "particles/w_particle_emitter.h"
#include "rendering/w_camera.h"
#include "rendering/w_pipeline.h"
#include "rendering/w_renderer.h"
#include "scene/w_scene.h"
#include "systems/w_particle_system.h"
#include "w_engine.h"

// TOCHECK: written without a GPU at hand. It has since drawn additive
// stretched billboards and trails with one camera and MSAA off. Still to
// try: soft particles against geometry, MSAA on, and two views open.

namespace wiesel {

namespace {

constexpr uint32_t kVerticesPerParticle = 6;
constexpr uint32_t kMinStreamCapacity = 1024;
constexpr uint32_t kDefaultTextureSize = 64;
// Salts for ParticleHash01, kept apart from the simulation's.
constexpr uint32_t kSaltTrailWidth = 101;
constexpr uint32_t kSaltTrailColor = 102;

// Soft round dot used when an effect names no texture.
std::shared_ptr<Texture> CreateDefaultTexture(Renderer& renderer) {
  std::vector<uint8_t> pixels(kDefaultTextureSize * kDefaultTextureSize * 4);
  float half = kDefaultTextureSize * 0.5f;
  for (uint32_t y = 0; y < kDefaultTextureSize; y++) {
    for (uint32_t x = 0; x < kDefaultTextureSize; x++) {
      float dx = (static_cast<float>(x) + 0.5f - half) / half;
      float dy = (static_cast<float>(y) + 0.5f - half) / half;
      float falloff =
          glm::clamp(1.0f - std::sqrt(dx * dx + dy * dy), 0.0f, 1.0f);
      falloff = falloff * falloff * (3.0f - 2.0f * falloff);
      size_t index = (static_cast<size_t>(y) * kDefaultTextureSize + x) * 4;
      pixels[index + 0] = 255;
      pixels[index + 1] = 255;
      pixels[index + 2] = 255;
      pixels[index + 3] = static_cast<uint8_t>(falloff * 255.0f);
    }
  }
  TextureProps props;
  props.type = TextureTypeDiffuse;
  props.generate_mipmaps = false;
  props.image_format = VK_FORMAT_R8G8B8A8_UNORM;
  props.width = kDefaultTextureSize;
  props.height = kDefaultTextureSize;
  return renderer.CreateTexture(pixels.data(), 4, props, {});
}

glm::vec4 SheetRect(const ParticleTextureSheetModule& sheet, float frame) {
  if (!sheet.enabled) {
    return {0.0f, 0.0f, 1.0f, 1.0f};
  }
  int32_t tiles_x = glm::max(sheet.tiles_x, 1);
  int32_t tiles_y = glm::max(sheet.tiles_y, 1);
  int32_t index =
      glm::clamp(static_cast<int32_t>(frame), 0, tiles_x * tiles_y - 1);
  glm::vec2 scale{1.0f / static_cast<float>(tiles_x),
                  1.0f / static_cast<float>(tiles_y)};
  return {static_cast<float>(index % tiles_x) * scale.x,
          static_cast<float>(index / tiles_x) * scale.y, scale.x, scale.y};
}

}  // namespace

ParticlePushConstant MakeParticleLook(ParticleBlendMode blend_mode,
                                      float soft_distance, float glow) {
  ParticlePushConstant constants;
  constants.additive = blend_mode == ParticleBlendMode::Additive ? 1.0f : 0.0f;
  constants.premultiplied =
      blend_mode == ParticleBlendMode::Premultiplied ? 1.0f : 0.0f;
  constants.soft_distance = glm::max(soft_distance, 0.0f);
  constants.glow = glm::clamp(glow, 0.0f, 1.0f);
  return constants;
}

ParticleFeature::ParticleFeature(std::shared_ptr<Renderer> renderer)
    : renderer_(std::move(renderer)) {
  SamplingMode msaa = renderer_->options().msaa_mode;

  auto vert = renderer_->CreateShader({ShaderTypeVertex, ShaderLangGLSL, "main",
                                       ShaderSourceSource,
                                       "engine://shaders/particle.vert"});
  auto trail_vert = renderer_->CreateShader(
      {ShaderTypeVertex, ShaderLangGLSL, "main", ShaderSourceSource,
       "engine://shaders/particle_trail.vert"});
  auto frag = renderer_->CreateShader({ShaderTypeFragment, ShaderLangGLSL,
                                       "main", ShaderSourceSource,
                                       "engine://shaders/particle.frag"});
  auto glow_frag = renderer_->CreateShader({ShaderTypeFragment,
                                            ShaderLangGLSL,
                                            "main",
                                            ShaderSourceSource,
                                            "engine://shaders/particle.frag",
                                            {"USE_GLOW_TARGET"}});

  buffer_layout_ = std::make_shared<DescriptorSetLayout>();
  buffer_layout_->AddBinding(VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                             VK_SHADER_STAGE_VERTEX_BIT);
  buffer_layout_->Bake();
  texture_layout_ = renderer_->GetDescriptorLayout("Present");

  push_constant_ = std::make_shared<ParticlePushConstant>();

  // All pipelines share one layout: geometry buffer, camera, particle
  // texture, scene depth. Blending is premultiplied, on the glow target too.
  auto make_pipeline = [&](const std::shared_ptr<Shader>& vertex_shader,
                           bool glow_target) {
    PipelineProperties props{};
    props.sampling_mode = msaa;
    props.cull_mode = CullModeNone;
    props.enable_alpha_blending = true;
    props.enable_depth_test = true;
    props.enable_depth_write = false;
    props.depth_compare_op = CompareOpLessOrEqual;
    auto pipeline = std::make_shared<Pipeline>(props);
    pipeline->AddColorAttachment(renderer_->GetSwapChainImageFormat());
    if (glow_target) {
      pipeline->AddColorAttachment(renderer_->GetSwapChainImageFormat());
    }
    pipeline->SetDepthAttachment(renderer_->FindDepthFormat());
    pipeline->AddPushConstant(push_constant_, VK_SHADER_STAGE_VERTEX_BIT |
                                                  VK_SHADER_STAGE_FRAGMENT_BIT);
    pipeline->AddInputLayout(buffer_layout_);
    pipeline->AddInputLayout(renderer_->GetDescriptorLayout("Global"));
    pipeline->AddInputLayout(texture_layout_);
    pipeline->AddInputLayout(texture_layout_);
    pipeline->AddShader(vertex_shader);
    pipeline->AddShader(glow_target ? glow_frag : frag);
    pipeline->Bake();
    return pipeline;
  };
  pipelines_ = {make_pipeline(vert, false), make_pipeline(trail_vert, false)};
  glow_pipelines_ = {make_pipeline(vert, true),
                     make_pipeline(trail_vert, true)};

  // Clamped, so a particle's edge never samples the opposite side of its
  // texture. The LOD range is wide enough for any mip chain.
  SamplerProps sampler_props{};
  sampler_props.address_mode = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
  sampler_ = std::make_shared<Sampler>(16, sampler_props);

  default_texture_ = CreateDefaultTexture(*renderer_);

  uint32_t frames = Renderer::GetMaxFramesInFlight();
  instance_stream_.debug_name = "ParticleFeature::instances";
  instance_stream_.element_size = sizeof(ParticleGpuInstance);
  instance_stream_.slots.resize(frames);
  trail_stream_.debug_name = "ParticleFeature::trail_vertices";
  trail_stream_.element_size = sizeof(ParticleGpuTrailVertex);
  trail_stream_.slots.resize(frames);
}

void ParticleFeature::SetupResources(RenderContext& ctx) {
  PROFILE_ZONE_SCOPED_N("ParticleFeature::SetupResources");
  auto& pool = ctx.resources;
  auto& renderer = *renderer_;
  SetupColorLayer(pool, renderer, "particle", ctx.viewport_size,
                  renderer.options().msaa_mode);

  // Soft particles compare against the G-buffer's view-space positions.
  auto scene_desc = std::make_shared<DescriptorSet>();
  scene_desc->SetLayout(texture_layout_);
  scene_desc->AddCombinedImageSampler(
      0, pool.GetTexture("geometry.view_pos_resolve")->image_views_[0],
      renderer.GetDefaultNearestSampler());
  scene_desc->Bake();
  pool.SetDescriptor("particle.scene_view_pos", scene_desc);
}

bool ParticleFeature::HasAnythingToDraw(MultiScene& scenes) const {
  bool found = false;
  scenes.ForEachScene([&found](Scene& scene) {
    if (found) {
      return;
    }
    auto view = scene.GetAllEntitiesWith<ParticleEmitterRuntime>();
    if (view.begin() != view.end()) {
      found = true;
      return;
    }
    // Line renderers draw here too, and need no emitter in the scene.
    auto lines = scene.GetAllEntitiesWith<LineRendererComponent>();
    if (lines.begin() != lines.end()) {
      found = true;
      return;
    }
    auto* system = scene.GetSystem<ParticleSystem>();
    if (system && system->HasPooledEmitters()) {
      found = true;
    }
  });
  return found;
}

void ParticleFeature::AddPasses(RenderGraph& graph,
                                RenderResourceRegistry& registry,
                                RenderContext& ctx) {
  PROFILE_ZONE_SCOPED_N("ParticleFeature::AddPasses");
  MultiScene& scenes = ctx.scenes;
  // The graph is rebuilt every frame, so a scene without particles pays for
  // neither the pass nor its composite.
  if (!HasAnythingToDraw(scenes)) {
    return;
  }

  CameraResourcePool* pool = &ctx.resources;
  SamplingMode msaa = renderer_->options().msaa_mode;

  RGColorTarget color =
      graph.ImportColor("ParticleColor", pool->GetTexture("particle.color"),
                        pool->GetTexture("particle.color_resolve"));
  RGResource depth = graph.ImportTexture(
      "ParticleDepth", pool->GetTexture("geometry.depth_stencil"));
  RGResource scene_view_pos = registry.Get("GeoViewPos");

  // Off, the pass is exactly what it was.
  // TOCHECK: not run on a GPU. Check with MSAA on and off, and that turning
  // Selective on and off while running leaves no validation message.
  bool write_glow = renderer_->options().SelectiveBloom();
  RGColorTarget glow;
  if (write_glow) {
    glow = graph.DeclareTransientColor(
        "particle.glow", static_cast<uint32_t>(ctx.viewport_size.x),
        static_cast<uint32_t>(ctx.viewport_size.y),
        renderer_->GetSwapChainImageFormat(), msaa);
  }

  View view;
  view.position = glm::vec3(ctx.camera.inv_view_matrix[3]);
  const glm::mat4& view_matrix = ctx.camera.view_matrix;
  view.forward =
      glm::vec3(view_matrix[0][2], view_matrix[1][2], view_matrix[2][2]);

  ParticleFeature* self = this;
  uint32_t pass = graph.AddPass("Particles", [self, &scenes, pool, view,
                                              write_glow](VkCommandBuffer cmd) {
    self->Collect(scenes, view);
    std::shared_ptr<DescriptorSet> instance_desc;
    std::shared_ptr<DescriptorSet> trail_desc;
    if (!self->Upload(instance_desc, trail_desc)) {
      return;
    }
    std::shared_ptr<DescriptorSet> global_desc =
        pool->GetDescriptor("GlobalDescriptor");
    std::shared_ptr<DescriptorSet> scene_desc =
        pool->GetDescriptor("particle.scene_view_pos");

    const PipelineSet& pipelines =
        write_glow ? self->glow_pipelines_ : self->pipelines_;
    Pipeline* bound = nullptr;
    for (const Batch& batch : self->batches_) {
      Pipeline* pipeline =
          batch.trail ? pipelines.trails.get() : pipelines.particles.get();
      *self->push_constant_ = batch.constants;
      if (bound != pipeline) {
        pipeline->Bind(cmd);
        bound = pipeline;
      } else {
        pipeline->PushConstants(cmd);
      }
      pipeline->BindDescriptorSets(
          cmd, {batch.trail ? trail_desc : instance_desc, global_desc,
                batch.texture, scene_desc});
      vkCmdDraw(cmd, batch.vertex_count, 1, 0, 0);
    }
  });

  // Color first: the order here is the order of the shader's outputs.
  graph.PassWritesColor(pass, color);
  if (write_glow) {
    graph.PassWritesColor(pass, glow);
  }
  graph.PassWritesDepthLoad(pass, depth);
  if (scene_view_pos.IsValid()) {
    graph.PassReadsTexture(pass, scene_view_pos);
  }
  graph.SetPassViewport(pass, ctx.viewport_size);
  graph.SetPassClearColor(pass, {0, 0, 0, 0});

  registry.Register("ParticleOut", color.resolve);
  if (write_glow) {
    registry.Register("ParticleGlow", glow.resolve);
  }
}

void ParticleFeature::Collect(MultiScene& scenes, const View& view) {
  PROFILE_ZONE_SCOPED_N("ParticleFeature::Collect");
  instances_.clear();
  trail_vertices_.clear();
  batches_.clear();

  scenes.ForEach<ParticleEmitterComponent, ParticleEmitterRuntime>(
      [&](Scene& scene, entt::entity entity) {
        auto& runtime = scene.GetComponent<ParticleEmitterRuntime>(entity);
        if (!runtime.emitter) {
          return;
        }
        auto& component = scene.GetComponent<ParticleEmitterComponent>(entity);
        CollectEmitter(*runtime.emitter, component.tint, view);
      });
  scenes.ForEachScene([&](Scene& scene) {
    auto* system = scene.GetSystem<ParticleSystem>();
    if (!system) {
      return;
    }
    system->ForEachPooled([&](const ParticleEmitter& emitter) {
      CollectEmitter(emitter, glm::vec4(1.0f), view);
    });
  });

  CollectLines(scenes, view);
  CollectScriptTrails(scenes, view);

  // Far emitters first. Stable, so an emitter's trails stay under its own
  // particles.
  std::stable_sort(batches_.begin(), batches_.end(),
                   [](const Batch& a, const Batch& b) {
                     return a.view_depth > b.view_depth;
                   });
}

// TOCHECK: line renderers have not been drawn on a GPU yet, and trails now
// share AppendRibbon with them. The ribbon shape is covered by tests.
void ParticleFeature::CollectLines(MultiScene& scenes, const View& view) {
  scenes.ForEach<LineRendererComponent, TransformComponent>(
      [&](Scene& scene, entt::entity entity) {
        auto& line = scene.GetComponent<LineRendererComponent>(entity);
        if (!line.enabled) {
          return;
        }
        auto& transform = scene.GetComponent<TransformComponent>(entity);
        BuildLineRibbon(line, transform.GetTransformMatrix(), ribbon_nodes_);
        uint32_t first = static_cast<uint32_t>(trail_vertices_.size());
        AppendRibbon(ribbon_nodes_, view.position, trail_vertices_);
        uint32_t vertex_count =
            static_cast<uint32_t>(trail_vertices_.size()) - first;
        if (vertex_count == 0) {
          return;
        }

        glm::vec3 center{0.0f};
        for (const RibbonNode& node : ribbon_nodes_) {
          center += node.position;
        }
        center /= static_cast<float>(ribbon_nodes_.size());

        Batch batch;
        batch.trail = true;
        batch.first = first;
        batch.vertex_count = vertex_count;
        batch.texture = GetTextureDescriptor(line.texture);
        batch.constants = MakeParticleLook(line.blend_mode, 0.0f, line.glow);
        batch.view_depth = glm::dot(center - view.position, view.forward);
        if (batch.texture) {
          batches_.push_back(std::move(batch));
        }
      });
}

void ParticleFeature::CollectEmitter(const ParticleEmitter& emitter,
                                     const glm::vec4& tint, const View& view) {
  for (const auto& sub : emitter.sub_emitters()) {
    if (sub) {
      CollectEmitter(*sub, tint, view);
    }
  }

  const auto& effect = emitter.effect();
  std::span<const Particle> particles = emitter.particles();
  if (!effect || particles.empty()) {
    return;
  }
  const ParticleEffectData& fx = *effect;

  bool world_space = emitter.IsWorldSpace();
  glm::mat4 to_world = emitter.GetRenderMatrix();
  glm::mat3 to_world_basis(to_world);

  world_positions_.resize(particles.size());
  glm::vec3 center{0.0f};
  for (size_t i = 0; i < particles.size(); i++) {
    glm::vec3 position = particles[i].position;
    if (!world_space) {
      position = glm::vec3(to_world * glm::vec4(position, 1.0f));
    }
    world_positions_[i] = position;
    center += position;
  }
  center /= static_cast<float>(particles.size());
  float view_depth = glm::dot(center - view.position, view.forward);

  ParticlePushConstant constants = MakeParticleLook(
      fx.renderer.blend_mode, fx.renderer.soft_distance, fx.renderer.glow);
  constants.render_mode = static_cast<uint32_t>(fx.renderer.render_mode);
  constants.length_scale = fx.renderer.length_scale;
  constants.speed_scale = fx.renderer.speed_scale;

  if (fx.trails.enabled && emitter.trails().max_points() > 0) {
    CollectTrails(emitter, tint, view, view_depth, constants);
  }

  // Mesh particles are drawn by the scene's mesh passes.
  if (fx.renderer.render_mode == ParticleRenderMode::None ||
      fx.renderer.render_mode == ParticleRenderMode::Mesh) {
    return;
  }

  order_.clear();
  for (size_t i = 0; i < particles.size(); i++) {
    if ((particles[i].flags & kParticleFlagGhost) == 0) {
      order_.push_back(static_cast<uint32_t>(i));
    }
  }
  if (order_.empty()) {
    return;
  }

  if (fx.renderer.sort_mode != ParticleSortMode::None) {
    sort_keys_.resize(particles.size());
    for (uint32_t index : order_) {
      switch (fx.renderer.sort_mode) {
        case ParticleSortMode::Distance:
          sort_keys_[index] =
              -glm::dot(world_positions_[index] - view.position, view.forward);
          break;
        case ParticleSortMode::OldestFirst:
          sort_keys_[index] = -particles[index].age;
          break;
        case ParticleSortMode::YoungestFirst:
          sort_keys_[index] = particles[index].age;
          break;
        case ParticleSortMode::None:
          break;
      }
    }
    std::sort(order_.begin(), order_.end(), [this](uint32_t a, uint32_t b) {
      return sort_keys_[a] < sort_keys_[b];
    });
  }

  uint32_t first = static_cast<uint32_t>(instances_.size());
  instances_.reserve(instances_.size() + order_.size());
  for (uint32_t index : order_) {
    const Particle& particle = particles[index];
    glm::vec3 velocity = particle.total_velocity;
    if (!world_space) {
      velocity = to_world_basis * velocity;
    }
    ParticleGpuInstance instance;
    instance.position_size = glm::vec4(world_positions_[index], particle.size);
    instance.color = particle.color * tint;
    instance.velocity_rotation = glm::vec4(velocity, particle.rotation);
    instance.uv_rect = SheetRect(fx.texture_sheet, particle.frame);
    instances_.push_back(instance);
  }

  Batch batch;
  batch.trail = false;
  batch.first = first;
  batch.vertex_count =
      static_cast<uint32_t>(order_.size()) * kVerticesPerParticle;
  batch.texture = GetTextureDescriptor(fx.renderer.texture);
  batch.constants = constants;
  batch.view_depth = view_depth;
  // No texture means even the built-in dot failed to create.
  if (batch.texture) {
    batches_.push_back(std::move(batch));
  }
}

// TOCHECK: script trails have not been drawn on a GPU. Their points, fading
// and recycling are covered by tests; the ribbon is the one particle trails
// draw.
void ParticleFeature::CollectScriptTrails(MultiScene& scenes,
                                          const View& view) {
  scenes.ForEachScene([&](Scene& scene) {
    auto* system = scene.GetSystem<ParticleSystem>();
    if (!system) {
      return;
    }
    const TrailSet& trails = system->trails();
    trails.ForEach([&](const TrailSet::Trail& trail) {
      auto fx = Engine::asset_manager().Get<ParticleEffectData>(trail.effect);
      if (!fx) {
        return;
      }
      const ParticleTrailModule& module = fx->trails;
      trails.BuildNodes(trail, ribbon_nodes_);
      if (ribbon_nodes_.size() < 2) {
        return;
      }
      float width_pick = ParticleHash01(trail.seed, kSaltTrailWidth);
      float color_pick = ParticleHash01(trail.seed, kSaltTrailColor);
      glm::vec3 center{0.0f};
      for (RibbonNode& node : ribbon_nodes_) {
        node.half_width = trail.width *
                          module.width_over_trail.Evaluate(node.u, width_pick) *
                          0.5f;
        node.color =
            trail.tint * module.color_over_trail.Evaluate(node.u, color_pick);
        center += node.position;
      }
      center /= static_cast<float>(ribbon_nodes_.size());

      uint32_t first = static_cast<uint32_t>(trail_vertices_.size());
      AppendRibbon(ribbon_nodes_, view.position, trail_vertices_);
      uint32_t vertex_count =
          static_cast<uint32_t>(trail_vertices_.size()) - first;
      if (vertex_count == 0) {
        return;
      }
      Batch batch;
      batch.trail = true;
      batch.first = first;
      batch.vertex_count = vertex_count;
      batch.texture = GetTextureDescriptor(
          module.texture.IsValid() ? module.texture : fx->renderer.texture);
      batch.constants =
          MakeParticleLook(fx->renderer.blend_mode, fx->renderer.soft_distance,
                           fx->renderer.glow);
      batch.view_depth = glm::dot(center - view.position, view.forward);
      if (batch.texture) {
        batches_.push_back(std::move(batch));
      }
    });
  });
}

void ParticleFeature::CollectTrails(const ParticleEmitter& emitter,
                                    const glm::vec4& tint, const View& view,
                                    float view_depth,
                                    const ParticlePushConstant& constants) {
  const ParticleEffectData& fx = *emitter.effect();
  const ParticleTrailModule& module = fx.trails;
  const ParticleTrailStore& trails = emitter.trails();
  std::span<const Particle> particles = emitter.particles();
  bool world_space = emitter.IsWorldSpace();
  glm::mat4 to_world = emitter.GetRenderMatrix();
  float now = emitter.clock();

  uint32_t first = static_cast<uint32_t>(trail_vertices_.size());
  for (size_t i = 0; i < particles.size(); i++) {
    const Particle& particle = particles[i];
    if (particle.trail == kParticleNoTrail) {
      continue;
    }
    float lifetime = glm::max(trails.Lifetime(particle.trail), 0.0001f);

    // Head to tail: the particle itself, then its stored points from newest
    // to oldest. A dead particle's ribbon starts at its last point. u holds
    // how far along the trail's lifetime a node is, 0 at the head.
    ribbon_nodes_.clear();
    if ((particle.flags & kParticleFlagGhost) == 0) {
      AddTrailNode(ribbon_nodes_, world_positions_[i], 0.0f);
    }
    uint32_t count = trails.Count(particle.trail);
    for (uint32_t k = 0; k < count; k++) {
      const ParticleTrailPoint& point = trails.Point(particle.trail, k);
      glm::vec3 position = point.position;
      if (!world_space) {
        position = glm::vec3(to_world * glm::vec4(position, 1.0f));
      }
      float along = (now - point.birth_time) / lifetime;
      if (!AddTrailNode(ribbon_nodes_, position, along)) {
        break;
      }
    }

    float base_width = module.size_affects_width ? particle.size : 1.0f;
    glm::vec4 base_color =
        (module.inherit_particle_color ? particle.color : glm::vec4(1.0f)) *
        tint;
    float width_pick = ParticleHash01(particle.seed, kSaltTrailWidth);
    float color_pick = ParticleHash01(particle.seed, kSaltTrailColor);
    for (RibbonNode& node : ribbon_nodes_) {
      node.half_width = base_width *
                        module.width_over_trail.Evaluate(node.u, width_pick) *
                        0.5f;
      node.color =
          base_color * module.color_over_trail.Evaluate(node.u, color_pick);
    }
    AppendRibbon(ribbon_nodes_, view.position, trail_vertices_);
  }

  uint32_t vertex_count = static_cast<uint32_t>(trail_vertices_.size()) - first;
  if (vertex_count == 0) {
    return;
  }
  Batch batch;
  batch.trail = true;
  batch.first = first;
  batch.vertex_count = vertex_count;
  batch.texture = GetTextureDescriptor(
      module.texture.IsValid() ? module.texture : fx.renderer.texture);
  batch.constants = constants;
  batch.view_depth = view_depth;
  // No texture means even the built-in dot failed to create.
  if (batch.texture) {
    batches_.push_back(std::move(batch));
  }
}

bool ParticleFeature::Upload(
    std::shared_ptr<DescriptorSet>& out_instances,
    std::shared_ptr<DescriptorSet>& out_trail_vertices) {
  if (batches_.empty()) {
    return false;
  }

  // A new frame starts each slot's buffer from the top again.
  uint64_t frame = renderer_->GetFrameCounter();
  if (frame != stream_frame_) {
    stream_frame_ = frame;
    uint32_t slot = renderer_->GetCurrentFrameIndex();
    instance_stream_.slots[slot].used = 0;
    trail_stream_.slots[slot].used = 0;
  }

  uint32_t instance_base = 0;
  if (!instances_.empty()) {
    void* dst =
        Reserve(instance_stream_, static_cast<uint32_t>(instances_.size()),
                instance_base, out_instances);
    std::memcpy(dst, instances_.data(),
                instances_.size() * sizeof(ParticleGpuInstance));
  }
  uint32_t trail_base = 0;
  if (!trail_vertices_.empty()) {
    void* dst =
        Reserve(trail_stream_, static_cast<uint32_t>(trail_vertices_.size()),
                trail_base, out_trail_vertices);
    std::memcpy(dst, trail_vertices_.data(),
                trail_vertices_.size() * sizeof(ParticleGpuTrailVertex));
  }
  for (Batch& batch : batches_) {
    batch.constants.first_element =
        (batch.trail ? trail_base : instance_base) + batch.first;
  }
  return true;
}

void* ParticleFeature::Reserve(StreamBuffer& stream, uint32_t count,
                               uint32_t& out_first,
                               std::shared_ptr<DescriptorSet>& out_descriptor) {
  StreamBuffer::Slot& slot = stream.slots[renderer_->GetCurrentFrameIndex()];
  if (slot.used + count > slot.capacity) {
    uint32_t capacity = glm::max(slot.capacity * 2, kMinStreamCapacity);
    while (slot.used + count > capacity) {
      capacity *= 2;
    }
    // Draws already recorded this frame still point at the old buffer, so it
    // has to outlive them. Their data stays where it is; new data continues
    // at the same index in the bigger one.
    if (slot.buffer) {
      renderer_->GetDeletionQueue().Push(
          [buffer = slot.buffer, descriptor = slot.descriptor]() {});
    }
    slot.buffer = renderer_->CreateStorageBuffer(
        stream.debug_name,
        static_cast<VkDeviceSize>(capacity) * stream.element_size);
    slot.descriptor = std::make_shared<DescriptorSet>();
    slot.descriptor->SetLayout(buffer_layout_);
    slot.descriptor->AddStorageBuffer(0, slot.buffer);
    slot.descriptor->Bake();
    slot.capacity = capacity;
  }
  out_first = slot.used;
  out_descriptor = slot.descriptor;
  void* dst = static_cast<uint8_t*>(slot.buffer->data_) +
              static_cast<size_t>(slot.used) * stream.element_size;
  slot.used += count;
  return dst;
}

std::shared_ptr<DescriptorSet> ParticleFeature::GetTextureDescriptor(
    AssetHandle handle) {
  std::shared_ptr<Texture> texture;
  if (handle.IsValid()) {
    texture = Engine::asset_manager().GetOrStartLoad<Texture>(handle);
    if (texture && !texture->is_allocated_) {
      texture = nullptr;
    }
  }
  if (!texture) {
    texture = default_texture_;
  }
  if (!texture || !texture->image_view_) {
    return nullptr;
  }

  // Keyed by address, checked against the owner: a reloaded texture can land
  // on the address of the one it replaced.
  auto it = texture_descriptors_.find(texture.get());
  if (it != texture_descriptors_.end() &&
      it->second.texture.lock() == texture) {
    return it->second.descriptor;
  }
  auto descriptor = std::make_shared<DescriptorSet>();
  descriptor->SetLayout(texture_layout_);
  descriptor->AddCombinedImageSampler(0, texture->image_view_, sampler_);
  descriptor->Bake();
  texture_descriptors_[texture.get()] = {texture, descriptor};
  return descriptor;
}

}  // namespace wiesel
