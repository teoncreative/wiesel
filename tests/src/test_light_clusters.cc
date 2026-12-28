
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include <random>

#include "scene/w_light_clusters.h"
#include "w_test.h"

using namespace wiesel;

namespace {

constexpr float kNear = 0.1f;
constexpr float kFar = 200.0f;

struct View {
  glm::mat4 view;
  glm::mat4 projection;
};

View Perspective() {
  return {glm::lookAtLH(glm::vec3(3.0f, 12.0f, -14.0f), glm::vec3(0.0f),
                        glm::vec3(0.0f, 1.0f, 0.0f)),
          glm::perspectiveLH_ZO(glm::radians(60.0f), 16.0f / 9.0f, kNear,
                                kFar)};
}

View Orthographic() {
  return {Perspective().view,
          glm::orthoLH_ZO(-16.0f, 16.0f, -9.0f, 9.0f, kNear, kFar)};
}

std::vector<LightPoint> Scatter(size_t count, float range) {
  std::mt19937 random(7);
  std::uniform_real_distribution<float> place(-40.0f, 40.0f);
  std::vector<LightPoint> lights(count);
  for (LightPoint& light : lights) {
    light.base.position = {place(random), place(random) * 0.1f, place(random)};
    light.range = range;
  }
  return lights;
}

// Looks at random points of the view. Returns the average length of the list
// of a cell, or nothing if one misses a light that reaches the point.
std::optional<float> ListLength(const LightClusters& clusters,
                                const std::vector<LightPoint>& lights,
                                const View& view) {
  std::mt19937 random(11);
  std::uniform_real_distribution<float> unit(0.0f, 1.0f);
  const glm::mat4 back = glm::inverse(view.projection * view.view);
  constexpr int kPoints = 20000;
  size_t total = 0;
  for (int i = 0; i < kPoints; i++) {
    const glm::vec2 place(unit(random), unit(random));
    const float z = 1.0f - std::pow(unit(random), 3.0f) * 0.05f;
    glm::vec4 world = back * glm::vec4(place * 2.0f - 1.0f, z, 1.0f);
    world /= world.w;
    const float depth = (view.view * world).z;
    const auto cell = clusters.At(place, depth);
    const auto everywhere = clusters.Everywhere();
    total += cell.size() + everywhere.size();
    for (uint32_t n = 0; n < lights.size(); n++) {
      if (glm::distance(glm::vec3(world), lights[n].base.position) >=
          lights[n].range * 0.9999f) {
        continue;
      }
      if (std::ranges::count(cell, n) + std::ranges::count(everywhere, n) !=
          1) {
        return std::nullopt;
      }
    }
  }
  return static_cast<float>(total) / kPoints;
}

}  // namespace

WIESEL_TEST(EveryLightIsInTheCellsItReaches) {
  for (const View& view : {Perspective(), Orthographic()}) {
    for (float range : {0.5f, 3.0f, 12.0f, 60.0f}) {
      std::vector<LightPoint> lights = Scatter(200, range);
      LightClusters clusters;
      clusters.Build(lights, view.view, view.projection, kNear, kFar);
      EXPECT_TRUE(ListLength(clusters, lights, view).has_value());
    }
  }
}

// The point of it: many small lights cost a pixel as much as a few.
WIESEL_TEST(PixelLooksAtFewOfManyLights) {
  View view = Perspective();
  std::vector<LightPoint> lights = Scatter(kMaxPointLights, 3.0f);
  LightClusters clusters;
  clusters.Build(lights, view.view, view.projection, kNear, kFar);
  std::optional<float> length = ListLength(clusters, lights, view);
  EXPECT_TRUE(length.has_value());
  EXPECT_TRUE(length.value_or(1e6f) < 16.0f);
  EXPECT_TRUE(clusters.words().size() <= LightClusters::kMaxWords);
}

// More than the lists have room for: slower, but nothing goes dark.
WIESEL_TEST(LightsWithoutRoomInTheListsAreStillThere) {
  View view = Perspective();
  std::vector<LightPoint> lights = Scatter(kMaxPointLights, 9.0f);
  LightClusters clusters;
  clusters.Build(lights, view.view, view.projection, kNear, kFar);
  EXPECT_TRUE(!clusters.Everywhere().empty());
  EXPECT_TRUE(ListLength(clusters, lights, view).has_value());
  EXPECT_TRUE(clusters.words().size() <= LightClusters::kMaxWords);
}

WIESEL_TEST(LightsBehindTheCameraAreInNoList) {
  View view = Perspective();
  std::vector<LightPoint> lights(1);
  lights[0].base.position = {3.0f, 30.0f, -40.0f};
  lights[0].range = 5.0f;
  LightClusters clusters;
  clusters.Build(lights, view.view, view.projection, kNear, kFar);
  EXPECT_TRUE(clusters.Everywhere().empty());
  EXPECT_TRUE(clusters.words().size() == 2 * (LightClusters::kCells + 1));
  clusters.Build({}, view.view, view.projection, kNear, kFar);
  EXPECT_TRUE(clusters.Everywhere().empty());
}
