//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include <nlohmann/json.hpp>

#include "rendering/w_camera.h"
#include "scene/w_component_registry.h"
#include "scene/w_fog.h"
#include "scene/w_scene.h"
#include "scene/w_scene_serializer.h"
#include "util/w_color.h"
#include "w_test.h"
#include "w_test_scene.h"

using namespace wiesel;

namespace {

// Planes that let everything in.
FrustumPlanes SeesAll() {
  FrustumPlanes planes{};
  for (glm::vec4* plane = &planes.Left; plane <= &planes.Far; plane++) {
    *plane = {0.0f, 1.0f, 0.0f, 1e6f};
  }
  return planes;
}

glm::vec3 IntoBox(const FogVolumeData& volume, const glm::vec3& point) {
  return glm::vec3(volume.to_box * glm::vec4(point, 1.0f));
}

}  // namespace

WIESEL_TEST(SceneWithoutFogDrawsNone) {
  FogUniformData data;
  SceneFog fog;
  EXPECT_TRUE(!BuildFogData(fog, {}, SeesAll(), {}, {}, data));
  fog.density = 0.2f;
  EXPECT_TRUE(BuildFogData(fog, {}, SeesAll(), {}, {}, data));
  EXPECT_NEAR(data.color_density.a, 0.2f, 1e-6f);
  EXPECT_NEAR(data.color_density.r, SrgbToLinear(fog.color.r), 1e-6f);
  fog.max_opacity = 0.0f;
  EXPECT_TRUE(!BuildFogData(fog, {}, SeesAll(), {}, {}, data));
}

WIESEL_TEST(FogVolumeFillsItsBox) {
  FogVolumeComponent volume;
  volume.size = {4.0f, 2.0f, 8.0f};
  volume.edge_softness = 0.5f;
  // Turned a quarter around, so its long side lies along x, and twice as high.
  glm::mat4 world = glm::translate(glm::mat4(1.0f), {10.0f, 3.0f, 0.0f}) *
                    glm::rotate(glm::mat4(1.0f), glm::half_pi<float>(),
                                glm::vec3(0.0f, 1.0f, 0.0f)) *
                    glm::scale(glm::mat4(1.0f), {1.0f, 2.0f, 1.0f});
  const PlacedFogVolume placed[] = {{&volume, world}};
  FogUniformData data;
  EXPECT_TRUE(BuildFogData({}, placed, SeesAll(), {}, {}, data));
  EXPECT_TRUE(data.volume_count == 1);
  EXPECT_NEAR(glm::length(IntoBox(data.volumes[0], {10.0f, 3.0f, 0.0f})), 0.0f,
              1e-5f);
  EXPECT_NEAR(std::abs(IntoBox(data.volumes[0], {14.0f, 3.0f, 0.0f}).z), 1.0f,
              1e-5f);
  EXPECT_NEAR(std::abs(IntoBox(data.volumes[0], {10.0f, 5.0f, 0.0f}).y), 1.0f,
              1e-5f);
  // Half a meter is a quarter of 2 meters, the same upwards at this scale.
  EXPECT_NEAR(data.volumes[0].softness.x, 0.25f, 1e-5f);
  EXPECT_NEAR(data.volumes[0].softness.y, 0.25f, 1e-5f);
  EXPECT_NEAR(data.volumes[0].softness.z, 0.125f, 1e-5f);

  // A box without a depth has nothing in it.
  volume.size.z = 0.0f;
  EXPECT_TRUE(!BuildFogData({}, placed, SeesAll(), {}, {}, data));
}

WIESEL_TEST(NearestFogVolumesAreKept) {
  FogVolumeComponent volume;
  volume.size = glm::vec3(1.0f);
  std::vector<PlacedFogVolume> placed;
  for (uint32_t i = 0; i < kMaxFogVolumes + 10; i++) {
    // The farthest first.
    const float x = static_cast<float>(3 * (kMaxFogVolumes + 10 - i));
    placed.push_back({&volume, glm::translate(glm::mat4(1.0f), {x, 0, 0})});
  }
  FogUniformData data;
  EXPECT_TRUE(BuildFogData({}, placed, SeesAll(), {}, {}, data));
  EXPECT_TRUE(data.volume_count == kMaxFogVolumes);
  EXPECT_NEAR(glm::length(IntoBox(data.volumes[0], {3.0f, 0.0f, 0.0f})), 0.0f,
              1e-5f);

  FrustumPlanes planes = SeesAll();
  planes.Left = {-1.0f, 0.0f, 0.0f, 7.0f};  // nothing past x = 7
  EXPECT_TRUE(BuildFogData({}, placed, planes, {}, {}, data));
  EXPECT_TRUE(data.volume_count == 2);
}

WIESEL_TEST(FogDriftsWithoutJumps) {
  SceneFog fog;
  fog.noise_size = 2.0f;
  fog.drift = {1.0f, 0.0f, -4.0f};
  glm::vec3 offset = AdvanceFogDrift(glm::vec3(0.0f), fog, 1.0f);
  EXPECT_NEAR(offset.x, 0.5f, 1e-5f);
  EXPECT_NEAR(offset.z, kFogNoisePeriod - 2.0f, 1e-4f);
  // Another direction goes on from where it is.
  fog.drift = {0.0f, 2.0f, 0.0f};
  offset = AdvanceFogDrift(offset, fog, 1.0f);
  EXPECT_NEAR(offset.x, 0.5f, 1e-5f);
  EXPECT_NEAR(offset.y, 1.0f, 1e-5f);
}

WIESEL_TEST(FogIsSavedWithItsScene) {
  Scene scene;
  EXPECT_TRUE(!nlohmann::json::parse(scene_serializer::SerializeToString(scene))
                   .contains("fog"));
  SceneFog& fog = scene.GetFog();
  fog.color = {0.1f, 0.2f, 0.3f};
  fog.density = 0.4f;
  fog.height = -2.5f;
  fog.softness = 0.7f;
  fog.noise_size = 9.0f;
  fog.noise_strength = 0.25f;
  fog.drift = {1.0f, 2.0f, 3.0f};
  fog.max_opacity = 0.6f;
  Entity entity = scene.CreateEntity("mist");
  auto& volume = entity.AddComponent<FogVolumeComponent>();
  volume.enabled = false;
  volume.size = {1.0f, 2.0f, 3.0f};
  volume.color = {0.5f, 0.6f, 0.7f};
  volume.density = 0.9f;
  volume.edge_softness = 0.3f;

  Scene copy;
  EXPECT_TRUE(scene_serializer::DeserializeFromString(
      copy, scene_serializer::SerializeToString(scene)));
  EXPECT_TRUE(copy.GetFog() == fog);
  Entity loaded(copy.FindEntityByName("mist"), &copy);
  EXPECT_TRUE(loaded.HasComponent<FogVolumeComponent>());
  const auto& same = loaded.GetComponent<FogVolumeComponent>();
  EXPECT_TRUE(!same.enabled && same.size == volume.size &&
              same.color == volume.color);
  EXPECT_NEAR(same.density, 0.9f, 1e-6f);
  EXPECT_NEAR(same.edge_softness, 0.3f, 1e-6f);
}
