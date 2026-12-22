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

#include <glm/glm.hpp>
#include <vector>

#include "asset/w_asset_handle.h"
#include "core/w_reflect.h"
#include "particles/w_particle_curve.h"
#include "particles/w_particle_effect.h"
#include "particles/w_ribbon.h"

namespace wiesel {

// Draws a camera-facing ribbon through a list of points: beams, lightning
// between two moving targets, paths. Scripts move the points; nothing is
// simulated. It is drawn by the particle pass with the trail shader, so it
// is unlit and blends like a particle.
WCLASS()

struct LineRendererComponent {
  WPROPERTY(Serializable)
  bool enabled = true;
  // Points are world positions instead of relative to the entity.
  WPROPERTY(Serializable)
  bool world_space = false;
  // Joins the last point back to the first.
  WPROPERTY(Serializable)
  bool loop = false;
  WPROPERTY(Serializable, Animatable)
  float width = 0.1f;
  WPROPERTY(Serializable, Animatable)
  glm::vec4 tint = {1.0f, 1.0f, 1.0f, 1.0f};
  // Empty uses the built-in soft dot, like particles.
  WPROPERTY(Serializable)
  AssetHandle texture;
  // World units one repeat of the texture covers along the line. 0 stretches
  // it once over the whole line.
  WPROPERTY(Serializable)
  float texture_tiling = 0.0f;
  // Share of the color, 0 to 1, the line sends to bloom in its selective
  // mode (RendererOptions::bloom_selective). Not read in the plain mode.
  WPROPERTY(Serializable, Animatable)
  float glow = 0.0f;

  ParticleBlendMode blend_mode = ParticleBlendMode::Alpha;
  // Start of the line to its end. The width curve scales `width`.
  ParticleCurve width_over_length{1.0f, 1.0f};
  ParticleGradient color_over_length{glm::vec4(1.0f), glm::vec4(1.0f)};

  std::vector<glm::vec3> points = {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}};
};

// The ribbon of a line renderer on an entity whose transform is `to_world`.
// Clears `nodes` first. Points that repeat the one before are skipped.
void BuildLineRibbon(const LineRendererComponent& line,
                     const glm::mat4& to_world, std::vector<RibbonNode>& nodes);

}  // namespace wiesel
