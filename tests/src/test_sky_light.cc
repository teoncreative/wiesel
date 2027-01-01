
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include <glm/gtc/packing.hpp>

#include "rendering/w_sky_light.h"
#include "w_test.h"

using namespace wiesel;

namespace {

using ColorOf = std::function<glm::vec3(const glm::vec3&)>;

SkyPicture MakeSky(uint32_t size, const ColorOf& color) {
  SkyPicture sky{size, {}};
  for (uint32_t side = 0; side < 6; side++) {
    for (uint32_t y = 0; y < size; y++) {
      for (uint32_t x = 0; x < size; x++) {
        const auto at = [size](uint32_t pixel) {
          return (2.0f * static_cast<float>(pixel) + 1.0f) /
                     static_cast<float>(size) -
                 1.0f;
        };
        const glm::vec3 c =
            color(glm::normalize(SkyDirection(side, at(x), at(y)))) * 255.0f;
        for (const float channel : {c.x, c.y, c.z, 255.0f}) {
          sky.pixels.push_back(static_cast<uint8_t>(channel + 0.5f));
        }
      }
    }
  }
  return sky;
}

glm::vec3 PixelOf(const std::vector<SkyLight::Pixel>& pixels, uint32_t size,
                  uint32_t side, uint32_t x, uint32_t y, size_t offset = 0) {
  return glm::unpackHalf4x16(
      pixels[offset + (size_t{side} * size + y) * size + x]);
}

}  // namespace

WIESEL_TEST(EvenSkyLightsEverythingTheSame) {
  const glm::vec3 color(0.2f, 0.4f, 0.8f);
  const SkyLight light =
      BuildSkyLight(MakeSky(100, [&](const glm::vec3&) { return color; }));
  for (const std::vector<SkyLight::Pixel>* pixels :
       {&light.diffuse, &light.mirrored}) {
    for (const SkyLight::Pixel pixel : *pixels) {
      EXPECT_TRUE(glm::distance(glm::vec3(glm::unpackHalf4x16(pixel)), color) <
                  0.005f);
    }
  }
}

WIESEL_TEST(SkyLightComesFromWhereTheSkyIsBright) {
  // White above the horizon, black below.
  const SkyLight light = BuildSkyLight(MakeSky(128, [](const glm::vec3& d) {
    return glm::vec3(d.y > 0.0f ? 1.0f : 0.0f);
  }));
  constexpr uint32_t kMiddle = SkyLight::kDiffuseSize / 2;
  const auto diffuse = [&](uint32_t side) {
    return PixelOf(light.diffuse, SkyLight::kDiffuseSize, side, kMiddle,
                   kMiddle)
        .x;
  };
  EXPECT_NEAR(diffuse(2), 1.0f, 0.02f);
  EXPECT_NEAR(diffuse(3), 0.0f, 0.02f);
  for (const uint32_t side : {0u, 1u, 4u, 5u}) {
    EXPECT_NEAR(diffuse(side), 0.5f, 0.06f);
  }
}

WIESEL_TEST(SkyLightHasItsSidesWhereTheSkyHasThem) {
  const ColorOf color = [](const glm::vec3& d) { return d * 0.4f + 0.5f; };
  const SkyLight light = BuildSkyLight(MakeSky(256, color));
  size_t offset = 0;
  for (uint32_t level = 0; level < SkyLight::kMirroredLevels; level++) {
    const uint32_t size = SkyLight::kMirroredSize >> level;
    // The rougher, the more of the surroundings are in it.
    const float tolerance = 0.02f + 0.08f * static_cast<float>(level);
    for (uint32_t side = 0; side < 6; side++) {
      const float s = 1.0f / static_cast<float>(size);
      const glm::vec3 expected =
          color(glm::normalize(SkyDirection(side, s, s)));
      const glm::vec3 pixel = PixelOf(light.mirrored, size, side, size / 2,
                                      size / 2, offset);
      EXPECT_TRUE(glm::distance(pixel, expected) < tolerance);
    }
    // A corner as well, where turned or mirrored sides would show.
    const glm::vec3 corner = PixelOf(light.mirrored, size, 0, 0, 0, offset);
    EXPECT_TRUE(glm::distance(corner, color(glm::normalize(glm::vec3(1.0f)))) <
                tolerance + 0.03f);
    offset += size_t{6} * size * size;
  }
  EXPECT_TRUE(offset == light.mirrored.size());
}

WIESEL_TEST(SkyLightComesBackAsItWas) {
  const SkyLight light = BuildSkyLight(
      MakeSky(32, [](const glm::vec3& d) { return d * 0.5f + 0.5f; }));
  std::vector<uint8_t> data = light.Serialize();
  const std::optional<SkyLight> back = SkyLight::Parse(data);
  EXPECT_TRUE(back && back->diffuse == light.diffuse &&
              back->mirrored == light.mirrored);
  data.resize(data.size() / 2);
  EXPECT_TRUE(!SkyLight::Parse(data));
}
