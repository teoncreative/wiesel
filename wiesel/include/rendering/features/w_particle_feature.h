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

#include "asset/w_asset_handle.h"
#include "particles/w_particle_effect.h"
#include "particles/w_ribbon.h"
#include "rendering/w_buffer.h"
#include "rendering/w_descriptor.h"
#include "rendering/w_descriptorlayout.h"
#include "rendering/w_render_feature.h"
#include "rendering/w_texture.h"

namespace wiesel {

class ParticleEmitter;
class Pipeline;

// One billboard particle. Matches ParticleInstance in particle.vert.
struct ParticleGpuInstance {
  glm::vec4 position_size;  // xyz world position, w size
  glm::vec4 color;
  glm::vec4 velocity_rotation;  // xyz world velocity, w rotation in radians
  glm::vec4 uv_rect;            // xy offset, zw scale
};

// One trail ribbon vertex. Matches TrailVertex in particle_trail.vert.
// Trail and line ribbons, as particle_trail.vert pulls them.
using ParticleGpuTrailVertex = RibbonVertex;

// Matches PushData in particle_push.glsl.
struct ParticlePushConstant {
  uint32_t first_element = 0;
  uint32_t render_mode = 0;
  float length_scale = 1.0f;
  float speed_scale = 0.0f;
  float additive = 0.0f;
  float premultiplied = 0.0f;
  float soft_distance = 0.0f;
  // Share of the color that goes to bloom in its selective mode.
  float glow = 0.0f;
};

static_assert(sizeof(ParticlePushConstant) == 32);

// The part of a draw's constants that particles, trails and lines all take
// from their settings.
ParticlePushConstant MakeParticleLook(ParticleBlendMode blend_mode,
                                      float soft_distance, float glow);

// Draws every particle emitter into its own color target, depth tested
// against the G-buffer, for Composite to lay over the lit scene. Particles
// are unlit and stay out of the entity-id buffer.
//
// With selective bloom (RendererOptions::SelectiveBloom) the pass has a
// second target, registered as "ParticleGlow": what each effect and line
// sends to bloom.
class ParticleFeature : public RenderFeature {
 public:
  explicit ParticleFeature(std::shared_ptr<Renderer> renderer);

  const std::string& GetName() const override { return name_; }

  void SetupResources(RenderContext& ctx) override;
  void AddPasses(RenderGraph& graph, RenderResourceRegistry& registry,
                 RenderContext& ctx) override;

 private:
  // A storage buffer rewritten every frame. One buffer per frame in flight,
  // so the GPU never reads a slot the CPU is filling. Each grows on demand.
  struct StreamBuffer {
    struct Slot {
      std::shared_ptr<UniformBuffer> buffer;
      std::shared_ptr<DescriptorSet> descriptor;
      uint32_t capacity = 0;  // elements
      uint32_t used = 0;
    };

    std::string debug_name;
    uint32_t element_size = 0;
    std::vector<Slot> slots;
  };

  // One draw call.
  struct Batch {
    bool trail = false;
    uint32_t first = 0;  // into this view's instances or trail vertices
    uint32_t vertex_count = 0;
    std::shared_ptr<DescriptorSet> texture;
    ParticlePushConstant constants;
    float view_depth = 0.0f;
  };

  struct View {
    glm::vec3 position{0.0f};
    glm::vec3 forward{0.0f, 0.0f, 1.0f};
  };

  struct TexturedDescriptor {
    std::weak_ptr<Texture> texture;
    std::shared_ptr<DescriptorSet> descriptor;
  };

  bool HasAnythingToDraw(MultiScene& scenes) const;
  // Fills instances_, trail_vertices_ and batches_ for one camera.
  void Collect(MultiScene& scenes, const View& view);
  void CollectEmitter(const ParticleEmitter& emitter, const glm::vec4& tint,
                      const View& view);
  void CollectLines(MultiScene& scenes, const View& view);
  // Trails scripts feed through a handle (ParticleSystem::trails).
  void CollectScriptTrails(MultiScene& scenes, const View& view);
  void CollectTrails(const ParticleEmitter& emitter, const glm::vec4& tint,
                     const View& view, float view_depth,
                     const ParticlePushConstant& constants);
  // Copies the collected data to the GPU and points the batches at it.
  // Returns false when there is nothing to draw.
  bool Upload(std::shared_ptr<DescriptorSet>& out_instances,
              std::shared_ptr<DescriptorSet>& out_trail_vertices);
  void* Reserve(StreamBuffer& stream, uint32_t count, uint32_t& out_first,
                std::shared_ptr<DescriptorSet>& out_descriptor);
  std::shared_ptr<DescriptorSet> GetTextureDescriptor(AssetHandle handle);

  static inline std::string name_ = "Particle";
  std::shared_ptr<Renderer> renderer_;

  // Particles and ribbons, each with and without the glow target.
  struct PipelineSet {
    std::shared_ptr<Pipeline> particles;
    std::shared_ptr<Pipeline> trails;
  };

  PipelineSet pipelines_;
  PipelineSet glow_pipelines_;
  std::shared_ptr<ParticlePushConstant> push_constant_;
  std::shared_ptr<DescriptorSetLayout> buffer_layout_;
  std::shared_ptr<DescriptorSetLayout> texture_layout_;
  std::shared_ptr<Sampler> sampler_;
  std::shared_ptr<Texture> default_texture_;
  std::unordered_map<Texture*, TexturedDescriptor> texture_descriptors_;

  StreamBuffer instance_stream_;
  StreamBuffer trail_stream_;
  uint64_t stream_frame_ = UINT64_MAX;

  // Scratch for the camera being drawn. Passes run one after another, so
  // sharing these between cameras is safe and saves the allocations.
  std::vector<ParticleGpuInstance> instances_;
  std::vector<ParticleGpuTrailVertex> trail_vertices_;
  std::vector<Batch> batches_;
  std::vector<glm::vec3> world_positions_;
  std::vector<uint32_t> order_;
  std::vector<float> sort_keys_;
  std::vector<RibbonNode> ribbon_nodes_;
};

}  // namespace wiesel
