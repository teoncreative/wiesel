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

#include <span>

#include "core/w_reflect.h"
#include "w_pch.h"

namespace wiesel {

struct FrustumPlanes;
class MultiScene;

// Fog over a whole scene: everything below a height, without a lower end, so
// it is thickest where the ground is lowest. Without density there is none.
struct SceneFog {
  glm::vec3 color = {0.75f, 0.8f, 0.85f};  // sRGB
  float density = 0.0f;                    // per meter
  float height = 1.0f;                     // where it ends at the top
  // From the top down to where it has its full density, in meters.
  float softness = 1.0f;
  // It drifts by in patches of this size, in meters. A strength of 0 is even
  // fog, 1 has holes in it.
  float noise_size = 4.0f;
  float noise_strength = 0.5f;
  glm::vec3 drift = {0.2f, 0.0f, 0.1f};  // meters per second
  // The most it covers of what is behind it, volumes included.
  float max_opacity = 0.8f;

  bool operator==(const SceneFog&) const = default;
};

// A box of fog, added to the fog of the scene. It follows the transform of its
// entity, and its patches are the ones of the scene.
WCLASS()
struct FogVolumeComponent {
  WPROPERTY(Serializable)
  bool enabled = true;
  WPROPERTY(Serializable, Animatable)
  glm::vec3 size = {4.0f, 2.0f, 4.0f};
  WPROPERTY(Serializable, Animatable)
  glm::vec3 color = {0.75f, 0.8f, 0.85f};
  WPROPERTY(Serializable, Animatable)
  float density = 0.3f;
  // From the sides inwards to where it has its full density, in meters.
  WPROPERTY(Serializable, Animatable)
  float edge_softness = 1.0f;
};

// More volumes than this in view and the nearest ones are drawn.
inline constexpr uint32_t kMaxFogVolumes = 32;

// Both match fog.glsl. Colors are linear.
struct alignas(16) FogVolumeData {
  glm::mat4 to_box;         // from the world, the box goes from -1 to 1
  glm::vec4 color_density;  // density per meter in a
  glm::vec4 softness;       // per axis, as a share of half the box
};

struct alignas(16) FogUniformData {
  glm::vec4 color_density;
  glm::vec4 layer;  // height, softness, noise strength, largest opacity
  glm::vec4 noise;  // how far it has drifted, and 1 / size, in patches
  uint32_t volume_count = 0;
  uint32_t steps = 0;
  uint32_t padding[2] = {};
  FogVolumeData volumes[kMaxFogVolumes];
};

static_assert(sizeof(FogVolumeData) == 96);
static_assert(offsetof(FogUniformData, volumes) == 64);

// One volume of a scene, placed in the world.
struct PlacedFogVolume {
  const FogVolumeComponent* fog = nullptr;
  glm::mat4 world = glm::mat4(1.0f);
};

// How far the patches have drifted after another moment, in patches. They
// repeat after kFogNoisePeriod, so the numbers stay small.
inline constexpr float kFogNoisePeriod = 256.0f;
glm::vec3 AdvanceFogDrift(const glm::vec3& offset, const SceneFog& fog,
                          float seconds);

// What the shaders need of the fog a camera sees. False when it sees none.
bool BuildFogData(const SceneFog& fog, std::span<const PlacedFogVolume> volumes,
                  const FrustumPlanes& frustum, const glm::vec3& eye,
                  const glm::vec3& drift, FogUniformData& out);

// The volumes of all scenes that have any density.
std::vector<PlacedFogVolume> CollectFogVolumes(MultiScene& scenes);

}  // namespace wiesel
