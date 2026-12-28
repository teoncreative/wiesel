//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "scene/w_fog.h"

#include "math/w_aabb.h"
#include "rendering/w_camera.h"
#include "scene/w_scene.h"
#include "util/w_color.h"

namespace wiesel {

glm::vec3 AdvanceFogDrift(const glm::vec3& offset, const SceneFog& fog,
                          float seconds) {
  const float patch = std::max(fog.noise_size, 0.01f);
  return glm::mod(offset + fog.drift * (seconds / patch),
                  glm::vec3(kFogNoisePeriod));
}

bool BuildFogData(const SceneFog& fog, std::span<const PlacedFogVolume> volumes,
                  const FrustumPlanes& frustum, const glm::vec3& eye,
                  const glm::vec3& drift, FogUniformData& out) {
  out.color_density =
      glm::vec4(SrgbToLinear(fog.color), std::max(fog.density, 0.0f));
  out.layer = {fog.height, std::max(fog.softness, 0.001f),
               glm::clamp(fog.noise_strength, 0.0f, 1.0f),
               glm::clamp(fog.max_opacity, 0.0f, 1.0f)};
  out.noise = glm::vec4(drift, 1.0f / std::max(fog.noise_size, 0.01f));

  std::vector<std::pair<float, const PlacedFogVolume*>> seen;
  for (const PlacedFogVolume& volume : volumes) {
    const glm::vec3 half = glm::abs(volume.fog->size) * 0.5f;
    if (std::min({half.x, half.y, half.z}) <= 0.0f ||
        glm::determinant(glm::mat3(volume.world)) == 0.0f) {
      continue;
    }
    const AABB bounds = AABB{-half, half}.Transformed(volume.world);
    if (!frustum.IsBoxOutside(bounds.min, bounds.max)) {
      const glm::vec3 nearest = glm::clamp(eye, bounds.min, bounds.max);
      seen.emplace_back(glm::distance(eye, nearest), &volume);
    }
  }
  // In a fixed order, or fog would flicker where two boxes meet.
  std::ranges::stable_sort(
      seen, [](const auto& a, const auto& b) { return a.first < b.first; });
  if (seen.size() > kMaxFogVolumes) {
    seen.resize(kMaxFogVolumes);
  }

  out.volume_count = static_cast<uint32_t>(seen.size());
  for (uint32_t i = 0; i < out.volume_count; i++) {
    const FogVolumeComponent& volume = *seen[i].second->fog;
    const glm::mat4& world = seen[i].second->world;
    const glm::vec3 half = glm::abs(volume.size) * 0.5f;
    const glm::vec3 scale(glm::length(glm::vec3(world[0])),
                          glm::length(glm::vec3(world[1])),
                          glm::length(glm::vec3(world[2])));
    out.volumes[i].to_box =
        glm::inverse(world * glm::scale(glm::mat4(1.0f), half));
    out.volumes[i].color_density =
        glm::vec4(SrgbToLinear(volume.color), volume.density);
    // Softer than half of the box would leave nothing at full density.
    out.volumes[i].softness = glm::vec4(
        glm::clamp(std::max(volume.edge_softness, 0.0f) / (half * scale),
                   0.001f, 1.0f),
        0.0f);
  }
  const bool any = out.color_density.a > 0.0f || out.volume_count > 0;
  return any && out.layer.w > 0.0f;
}

std::vector<PlacedFogVolume> CollectFogVolumes(MultiScene& scenes) {
  std::vector<PlacedFogVolume> volumes;
  scenes.ForEach<FogVolumeComponent, TransformComponent>(
      [&volumes](Scene& scene, entt::entity entity) {
        const auto& fog = scene.GetComponent<FogVolumeComponent>(entity);
        if (fog.enabled && fog.density > 0.0f) {
          volumes.push_back(
              {&fog, scene.GetComponent<TransformComponent>(entity)
                         .GetTransformMatrix()});
        }
      });
  return volumes;
}

}  // namespace wiesel
