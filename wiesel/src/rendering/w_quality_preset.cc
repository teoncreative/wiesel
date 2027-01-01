//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "rendering/w_quality_preset.h"

#include "rendering/w_renderer.h"

namespace wiesel {

namespace {

struct PresetValues {
  float render_scale;
  float lod_pixel_error;
  int texture_quality;
  int shadow_map_resolution;
  int anisotropic_filtering;
  int fog_quality;
  AntiAliasingMode aa_mode;
  bool ssao;
  bool reflections;
  bool particle_lights;
  bool rt_shadows;
};

// From Low to Ultra.
constexpr PresetValues kPresets[] = {
    {0.7f, 4.0f, 2, 1024, 2, 0, AntiAliasingMode::FXAA, false, false, false,
     false},
    {0.85f, 2.0f, 1, 2048, 4, 1, AntiAliasingMode::FXAA, false, false, true,
     false},
    {1.0f, 1.0f, 0, 2048, 8, 2, AntiAliasingMode::TAA, true, true, true, false},
    {1.0f, 0.5f, 0, 4096, 16, 2, AntiAliasingMode::TAA, true, true, true, true},
};

constexpr uint64_t kGigabyte = 1024ull * 1024 * 1024;

}  // namespace

void ApplyQualityPreset(RendererOptions& options, QualityPreset preset) {
  const int index = std::clamp(static_cast<int>(preset), 0,
                               static_cast<int>(std::size(kPresets)) - 1);
  const PresetValues& values = kPresets[index];
  options.render_scale = values.render_scale;
  options.lod_pixel_error = values.lod_pixel_error;
  options.texture_quality = values.texture_quality;
  options.character_texture_quality = values.texture_quality;
  options.shadows_enabled = true;
  options.shadow_map_resolution = values.shadow_map_resolution;
  options.anisotropic_filtering = values.anisotropic_filtering;
  options.fog_quality = values.fog_quality;
  options.aa_mode = values.aa_mode;
  options.ssao_enabled = values.ssao;
  options.reflections_enabled = values.reflections;
  options.particle_lights_enabled = values.particle_lights;
  options.rt_shadows_enabled = values.rt_shadows;
}

QualityPreset RecommendQualityPreset(VkPhysicalDeviceType device_type,
                                     uint64_t device_memory) {
  if (device_type != VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) {
    return QualityPreset::Low;
  }
  // Cards report a little less than what is printed on the box.
  if (device_memory < 5 * kGigabyte) {
    return QualityPreset::Medium;
  }
  if (device_memory < 11 * kGigabyte) {
    return QualityPreset::High;
  }
  return QualityPreset::Ultra;
}

}  // namespace wiesel
