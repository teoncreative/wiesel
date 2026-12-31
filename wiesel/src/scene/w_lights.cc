//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "scene/w_lights.h"

#include <glm/gtx/norm.hpp>

#include "scene/w_components.h"
#include "scene/w_scene.h"
#include "systems/w_particle_system.h"

namespace wiesel {

namespace {

// Light this faint, in linear light, changes no pixel by a step.
constexpr float kFaint = 0.0002f;
constexpr float kFarthest = 10000.0f;

}  // namespace

float ShineRange(const LightPoint& light) {
  if (light.range > 0.0f) {
    return light.range;
  }
  const LightBase& base = light.base;
  float brightest = std::max({base.color.x, base.color.y, base.color.z}) *
                    base.density *
                    std::max({base.ambient, base.diffuse, base.specular});
  // brightest / (constant + linear * d + exp * d * d) = kFaint
  float missing = brightest / kFaint - light.constant;
  if (missing <= 0.0f) {
    return 0.0f;
  }
  if (light.exp < 1e-6f) {
    return light.linear < 1e-6f
               ? kFarthest
               : std::min(missing / light.linear, kFarthest);
  }
  float root = std::sqrt(light.linear * light.linear +
                         4.0f * light.exp * missing);
  return std::min((root - light.linear) / (2.0f * light.exp), kFarthest);
}

void LightGatherer::AddDirectOf(Scene& scene) {
  entt::registry& registry = scene.GetRegistry();
  // A view hands out the newest component first. Oldest first is the order
  // the lights were made in, and the order a saved scene loads them in.
  size_t first = direct_.size();
  for (auto [entity, light, transform] :
       registry.view<LightDirectComponent, TransformComponent>().each()) {
    AddDirect(light.light_data, transform.GetWorldPosition(),
              transform.LocalToWorldDirection({0, 0, -1}));
  }
  std::reverse(direct_.begin() + first, direct_.end());
}

void LightGatherer::Add(Scene& scene) {
  AddDirectOf(scene);
  entt::registry& registry = scene.GetRegistry();
  for (auto [entity, light, transform] :
       registry.view<LightPointComponent, TransformComponent>().each()) {
    AddPoint(light.light_data, transform.GetWorldPosition());
  }
}

void LightGatherer::AddParticlesOf(Scene& scene) {
  const auto* particles = scene.GetSystem<ParticleSystem>();
  if (!particles) {
    return;
  }
  particles_.clear();
  particles->AppendLights(scene, particles_);
  for (const ParticleLight& particle : particles_) {
    LightPoint light;
    light.base.color = particle.color;
    light.base.density = particle.intensity;
    light.base.ambient = 0.0f;
    light.range = particle.range;
    // A tenth is left at the end, where the range fades it out.
    light.linear = 0.0f;
    light.exp = 9.0f / (particle.range * particle.range);
    light.cast_shadows = 0;
    AddPoint(light, particle.position);
  }
}

void LightGatherer::AddDirect(const LightDirect& light,
                              const glm::vec3& position,
                              const glm::vec3& direction) {
  LightDirect& added = direct_.emplace_back(light);
  added.base.position = position;
  added.base.color = SrgbToLinear(light.base.color);
  added.direction = direction;
}

void LightGatherer::AddPoint(const LightPoint& light,
                             const glm::vec3& position) {
  LightPoint& added = point_.emplace_back(light);
  added.base.position = position;
  added.base.color = SrgbToLinear(light.base.color);
  added.range = ShineRange(added);
}

void LightGatherer::SortByDistance(std::span<const glm::vec3> views) {
  // Each distance is worked out once. Fast math may give another last bit when
  // a comparison works it out again, and a sort that gets two answers to one
  // question writes past its list. As whole numbers, distances keep their
  // order, and one that is not a number is only far away.
  ranks_.clear();
  for (const LightPoint& light : point_) {
    float nearest = std::numeric_limits<float>::max();
    for (const glm::vec3& view : views) {
      nearest = std::min(nearest, glm::distance2(light.base.position, view));
    }
    ranks_.push_back({std::bit_cast<uint32_t>(nearest),
                      static_cast<uint32_t>(ranks_.size())});
  }
  std::ranges::sort(ranks_);
  sorted_.clear();
  for (const auto& [distance, index] : ranks_) {
    sorted_.push_back(point_[index]);
  }
  point_.swap(sorted_);
}

LightsSkipped LightGatherer::Write(LightsUniformData& lights,
                                   std::vector<LightPoint>& points,
                                   std::span<const glm::vec3> views) {
  LightsSkipped skipped;
  std::stable_partition(
      direct_.begin(), direct_.end(),
      [](const LightDirect& light) { return light.cast_shadows != 0; });
  if (direct_.size() > MAX_LIGHTS) {
    skipped.direct = static_cast<uint32_t>(direct_.size() - MAX_LIGHTS);
    direct_.resize(MAX_LIGHTS);
  }
  // Ray traced shadows have room for the first ones of a long list, so the
  // nearest lead it.
  if (point_.size() > MAX_LIGHTS && !views.empty()) {
    SortByDistance(views);
  }
  if (point_.size() > kMaxPointLights) {
    skipped.point = static_cast<uint32_t>(point_.size() - kMaxPointLights);
    point_.resize(kMaxPointLights);
  }
  std::stable_partition(
      point_.begin(), point_.end(),
      [](const LightPoint& light) { return light.cast_shadows != 0; });
  lights.direct_light_count = static_cast<uint32_t>(direct_.size());
  lights.point_light_count = static_cast<uint32_t>(point_.size());
  std::copy(direct_.begin(), direct_.end(), lights.direct_lights);
  points.swap(point_);
  direct_.clear();
  point_.clear();
  return skipped;
}

}  // namespace wiesel
