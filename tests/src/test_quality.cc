//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "rendering/w_camera.h"
#include "rendering/w_quality_preset.h"
#include "rendering/w_renderer.h"
#include "w_test.h"

using namespace wiesel;

WIESEL_TEST(PresetsGetMoreExpensive) {
  RendererOptions previous;
  ApplyQualityPreset(previous, QualityPreset::Low);
  for (QualityPreset preset :
       {QualityPreset::Medium, QualityPreset::High, QualityPreset::Ultra}) {
    RendererOptions options;
    ApplyQualityPreset(options, preset);
    EXPECT_TRUE(options.render_scale >= previous.render_scale);
    EXPECT_TRUE(options.lod_pixel_error < previous.lod_pixel_error);
    EXPECT_TRUE(options.texture_quality <= previous.texture_quality);
    EXPECT_TRUE(options.fog_quality >= previous.fog_quality);
    EXPECT_TRUE(options.shadow_map_resolution >=
                previous.shadow_map_resolution);
    previous = options;
  }
}

WIESEL_TEST(PresetsKeepTheLookOfAGame) {
  RendererOptions options;
  options.exposure = 1.7f;
  options.bloom_enabled = false;
  options.motion_blur_enabled = true;
  ApplyQualityPreset(options, QualityPreset::Low);
  EXPECT_NEAR(options.exposure, 1.7f, 1e-6);
  EXPECT_TRUE(!options.bloom_enabled);
  EXPECT_TRUE(options.motion_blur_enabled);
}

WIESEL_TEST(PresetGuessFollowsTheGraphicsCard) {
  constexpr uint64_t kGigabyte = 1024ull * 1024 * 1024;
  // Shared memory says nothing about the speed of an integrated GPU.
  EXPECT_TRUE(RecommendQualityPreset(VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU,
                                     32 * kGigabyte) == QualityPreset::Low);
  EXPECT_TRUE(RecommendQualityPreset(VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU,
                                     4 * kGigabyte) == QualityPreset::Medium);
  EXPECT_TRUE(RecommendQualityPreset(VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU,
                                     8 * kGigabyte) == QualityPreset::High);
  EXPECT_TRUE(RecommendQualityPreset(VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU,
                                     16 * kGigabyte) == QualityPreset::Ultra);
}

WIESEL_TEST(RenderScaleSizesTheScene) {
  glm::vec2 size = ScaledSceneSize({1920.0f, 1080.0f}, 0.5f);
  EXPECT_TRUE(size == glm::vec2(960.0f, 540.0f));
  // At 1 the size stays exactly the one of the screen.
  size = ScaledSceneSize({1367.0f, 769.0f}, 1.0f);
  EXPECT_TRUE(size == glm::vec2(1367.0f, 769.0f));
  size = ScaledSceneSize({1367.0f, 769.0f}, 0.7f);
  EXPECT_TRUE(size == glm::vec2(957.0f, 538.0f));
  size = ScaledSceneSize({100.0f, 1.0f}, 0.0f);
  EXPECT_TRUE(size == glm::vec2(25.0f, 1.0f));
}
