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

#include "particles/w_particle_component.h"
#include "scene/w_lights.h"
#include "scene/w_scene.h"
#include "scene/w_scene_serializer.h"
#include "systems/w_particle_system.h"
#include "w_test.h"

using namespace wiesel;

namespace {

LightPoint PointWithDensity(float density) {
  LightPoint light;
  light.base.density = density;
  return light;
}

}  // namespace

WIESEL_TEST(LightsUnderTheLimitKeepTheirOrder) {
  LightGatherer gatherer;
  LightsUniformData lights;
  std::vector<LightPoint> points;
  for (int i = 0; i < 5; i++) {
    gatherer.AddPoint(PointWithDensity(static_cast<float>(i)),
                      {static_cast<float>(10 - i), 0, 0});
  }
  glm::vec3 focus = {0, 0, 0};
  LightsSkipped skipped = gatherer.Write(lights, points, {&focus, 1});

  EXPECT_TRUE(skipped == LightsSkipped{});
  EXPECT_TRUE(lights.point_light_count == 5);
  // Nothing is sorted while everything fits.
  for (int i = 0; i < 5; i++) {
    EXPECT_NEAR(points[i].base.density, static_cast<float>(i),
                1e-6f);
  }
}

// One light past the limit used to be written past the end of the list.
WIESEL_TEST(PointLightsOverTheLimitKeepTheNearest) {
  LightGatherer gatherer;
  LightsUniformData lights;
  std::vector<LightPoint> points;
  // Light i sits i units from the focus, added farthest first.
  const int total = kMaxPointLights + 9;
  for (int i = total - 1; i >= 0; i--) {
    gatherer.AddPoint(PointWithDensity(static_cast<float>(i)),
                      {0, static_cast<float>(i), 0});
  }
  glm::vec3 focus = {0, 0, 0};
  LightsSkipped skipped = gatherer.Write(lights, points, {&focus, 1});

  EXPECT_TRUE(skipped.point == 9);
  EXPECT_TRUE(skipped.direct == 0);
  EXPECT_TRUE(lights.point_light_count == kMaxPointLights);
  for (int i = 0; i < static_cast<int>(kMaxPointLights); i++) {
    EXPECT_NEAR(points[i].base.density, static_cast<float>(i),
                1e-6f);
  }
}

// Two players far apart: both keep the lights around them.
WIESEL_TEST(PointLightsOverTheLimitKeepTheNearestOfEveryView) {
  LightGatherer gatherer;
  LightsUniformData lights;
  std::vector<LightPoint> points;
  const int half = static_cast<int>(kMaxPointLights) / 2;
  for (int i = half + 9; i >= 0; i--) {
    gatherer.AddPoint(PointWithDensity(static_cast<float>(i)),
                      {-5000.0f, static_cast<float>(i), 0});
    gatherer.AddPoint(PointWithDensity(static_cast<float>(i)),
                      {5000.0f, static_cast<float>(i), 0});
  }
  const std::array<glm::vec3, 2> views = {glm::vec3(-5000.0f, 0, 0),
                                          glm::vec3(5000.0f, 0, 0)};
  gatherer.Write(lights, points, views);

  EXPECT_TRUE(lights.point_light_count == kMaxPointLights);
  int left = 0;
  for (const LightPoint& light : points) {
    EXPECT_TRUE(light.base.density < static_cast<float>(half));
    left += light.base.position.x < 0;
  }
  EXPECT_TRUE(left == half);
}

// Sparks shine from the same places, which are as far away as each other. A
// sort that takes them for different in one comparison and for equal in the
// next writes past the list, which breaks memory and loses lights.
WIESEL_TEST(PointLightsAtTheSamePlacesAreSortedForSeveralViews) {
  std::mt19937 random(7);
  std::uniform_real_distribution<float> place(-60.0f, 60.0f);
  LightGatherer gatherer;
  LightsUniformData lights;
  std::vector<LightPoint> points;
  for (int round = 0; round < 3000; round++) {
    std::vector<glm::vec3> places(1 + random() % 40);
    for (glm::vec3& at : places) {
      at = {place(random), place(random) * 0.1f, place(random)};
    }
    const int total = 17 + static_cast<int>(random() % 600);
    for (int i = 0; i < total; i++) {
      gatherer.AddPoint(PointWithDensity(static_cast<float>(i)),
                        places[random() % places.size()]);
    }
    std::array<glm::vec3, 4> views;
    for (glm::vec3& view : views) {
      view = {place(random), 17.0f, place(random)};
    }
    gatherer.Write(lights, points,
                   std::span<const glm::vec3>(views).first(1 + round % 4));

    std::vector<bool> found(total, false);
    for (const LightPoint& light : points) {
      found[static_cast<size_t>(light.base.density)] = true;
    }
    EXPECT_TRUE(std::ranges::count(found, true) == total);
  }
}

WIESEL_TEST(PointLightsOverTheLimitWithoutFocusKeepTheFirst) {
  LightGatherer gatherer;
  LightsUniformData lights;
  std::vector<LightPoint> points;
  for (int i = 0; i < static_cast<int>(kMaxPointLights) + 3; i++) {
    gatherer.AddPoint(PointWithDensity(static_cast<float>(i)),
                      {0, static_cast<float>(100 - i), 0});
  }
  LightsSkipped skipped = gatherer.Write(lights, points);

  EXPECT_TRUE(skipped.point == 3);
  EXPECT_TRUE(lights.point_light_count == kMaxPointLights);
  EXPECT_NEAR(points[0].base.density, 0.0f, 1e-6f);
  EXPECT_NEAR(points[kMaxPointLights - 1].base.density,
              static_cast<float>(kMaxPointLights - 1), 1e-6f);
}

// The first directional light casts the cascaded shadows, so it has to stay
// first whatever the focus is.
WIESEL_TEST(DirectionalLightsKeepTheirOrder) {
  LightGatherer gatherer;
  LightsUniformData lights;
  std::vector<LightPoint> points;
  for (int i = 0; i < MAX_LIGHTS + 2; i++) {
    LightDirect light;
    light.shadow_softness = static_cast<float>(i);
    gatherer.AddDirect(light, {0, static_cast<float>(100 - i), 0}, {0, -1, 0});
  }
  glm::vec3 focus = {0, 0, 0};
  LightsSkipped skipped = gatherer.Write(lights, points, {&focus, 1});

  EXPECT_TRUE(skipped.direct == 2);
  EXPECT_TRUE(lights.direct_light_count == MAX_LIGHTS);
  for (int i = 0; i < MAX_LIGHTS; i++) {
    EXPECT_NEAR(lights.direct_lights[i].shadow_softness, static_cast<float>(i),
                1e-6f);
  }
}

WIESEL_TEST(WriteStartsTheNextListEmpty) {
  LightGatherer gatherer;
  LightsUniformData lights;
  std::vector<LightPoint> points;
  gatherer.AddPoint(LightPoint{}, {1, 2, 3});
  gatherer.AddDirect(LightDirect{}, {0, 0, 0}, {0, -1, 0});
  gatherer.Write(lights, points);
  EXPECT_TRUE(lights.point_light_count == 1);
  EXPECT_TRUE(lights.direct_light_count == 1);
  EXPECT_NEAR(points[0].base.position.y, 2.0f, 1e-6f);
  EXPECT_NEAR(lights.direct_lights[0].direction.y, -1.0f, 1e-6f);

  gatherer.Write(lights, points);
  EXPECT_TRUE(lights.point_light_count == 0);
  EXPECT_TRUE(lights.direct_light_count == 0);
}

WIESEL_TEST(GathererReadsTheLightsOfAScene) {
  Scene scene;
  Entity sun = scene.CreateEntity("sun");
  sun.AddComponent<LightDirectComponent>().light_data.shadow_softness = 2.5f;
  Entity lamp = scene.CreateEntity("lamp");
  lamp.AddComponent<LightPointComponent>().light_data.linear = 0.5f;
  scene.CreateEntity("neither");

  LightGatherer gatherer;
  LightsUniformData lights;
  std::vector<LightPoint> points;
  gatherer.Add(scene);
  gatherer.Write(lights, points);

  EXPECT_TRUE(lights.direct_light_count == 1);
  EXPECT_TRUE(lights.point_light_count == 1);
  EXPECT_NEAR(lights.direct_lights[0].shadow_softness, 2.5f, 1e-6f);
  EXPECT_NEAR(points[0].linear, 0.5f, 1e-6f);
}

namespace {

// The directional lights of a scene as the frame lists them, by the
// softness each test gives them as a name.
std::vector<float> SunOrder(Scene& scene, bool* has_sun = nullptr) {
  LightGatherer gatherer;
  LightsUniformData lights;
  std::vector<LightPoint> points;
  gatherer.Add(scene);
  gatherer.Write(lights, points);
  if (has_sun) {
    *has_sun = HasSun(lights);
  }
  std::vector<float> order;
  for (uint32_t i = 0; i < lights.direct_light_count; i++) {
    order.push_back(lights.direct_lights[i].shadow_softness);
  }
  return order;
}

Entity AddDirectional(Scene& scene, float softness, bool cast_shadows) {
  Entity entity = scene.CreateEntity("light");
  LightDirect& light = entity.AddComponent<LightDirectComponent>().light_data;
  light.shadow_softness = softness;
  light.cast_shadows = cast_shadows ? 1 : 0;
  return entity;
}

}  // namespace

// Adding a light later must not make it the one that casts the shadows.
WIESEL_TEST(FirstDirectionalLightMadeIsTheSun) {
  Scene scene;
  AddDirectional(scene, 1.0f, true);
  scene.CreateEntity("something else");
  AddDirectional(scene, 2.0f, true);
  AddDirectional(scene, 3.0f, true);

  bool has_sun = false;
  EXPECT_TRUE(SunOrder(scene, &has_sun) == (std::vector<float>{1, 2, 3}));
  EXPECT_TRUE(has_sun);
}

WIESEL_TEST(FillLightNeverLeadsTheList) {
  Scene scene;
  AddDirectional(scene, 1.0f, false);
  AddDirectional(scene, 2.0f, true);
  AddDirectional(scene, 3.0f, false);
  AddDirectional(scene, 4.0f, true);

  bool has_sun = false;
  EXPECT_TRUE(SunOrder(scene, &has_sun) == (std::vector<float>{2, 4, 1, 3}));
  EXPECT_TRUE(has_sun);

  // With fill lights only there is no sun, so no cascades are set up.
  Scene fills;
  AddDirectional(fills, 1.0f, false);
  AddDirectional(fills, 2.0f, false);
  EXPECT_TRUE(SunOrder(fills, &has_sun) == (std::vector<float>{1, 2}));
  EXPECT_TRUE(!has_sun);

  Scene empty;
  SunOrder(empty, &has_sun);
  EXPECT_TRUE(!has_sun);
}

WIESEL_TEST(SunStaysTheSunThroughSaveAndReload) {
  Scene scene;
  AddDirectional(scene, 1.0f, false);
  AddDirectional(scene, 2.0f, true);
  AddDirectional(scene, 3.0f, true);
  std::vector<float> before = SunOrder(scene);

  Scene loaded;
  EXPECT_TRUE(scene_serializer::DeserializeFromString(
      loaded, scene_serializer::SerializeToString(scene)));
  EXPECT_TRUE(SunOrder(loaded) == before);

  Scene twice;
  EXPECT_TRUE(scene_serializer::DeserializeFromString(
      twice, scene_serializer::SerializeToString(loaded)));
  EXPECT_TRUE(SunOrder(twice) == before);
}

// With several scenes loaded, the first scene's sun leads.
WIESEL_TEST(ScenesAddTheirLightsInLoadOrder) {
  Scene first;
  AddDirectional(first, 1.0f, true);
  Scene second;
  AddDirectional(second, 2.0f, true);
  AddDirectional(second, 3.0f, false);

  LightGatherer gatherer;
  LightsUniformData lights;
  std::vector<LightPoint> points;
  gatherer.Add(first);
  gatherer.Add(second);
  gatherer.Write(lights, points);
  EXPECT_TRUE(lights.direct_light_count == 3);
  EXPECT_NEAR(lights.direct_lights[0].shadow_softness, 1.0f, 1e-6f);
  EXPECT_NEAR(lights.direct_lights[1].shadow_softness, 2.0f, 1e-6f);
  EXPECT_NEAR(lights.direct_lights[2].shadow_softness, 3.0f, 1e-6f);
}

WIESEL_TEST(ColorSpacesUndoEachOther) {
  for (float c : {0.0f, 0.02f, 0.2f, 0.5f, 1.0f, 1.7f}) {
    EXPECT_NEAR(LinearToSrgb(SrgbToLinear(c)), c, 1e-5f);
  }
  EXPECT_NEAR(SrgbToLinear(0.5f), 0.2140f, 1e-4f);
}

// Lights are picked in sRGB like every color and shine in linear light.
WIESEL_TEST(LightsAreGatheredInLinearLight) {
  LightDirect light;
  light.base.color = {1.0f, 0.5f, 0.0f};
  LightGatherer gatherer;
  gatherer.AddDirect(light, {0, 0, 0}, {0, -1, 0});
  LightsUniformData lights;
  std::vector<LightPoint> points;
  gatherer.Write(lights, points);
  EXPECT_NEAR(lights.direct_lights[0].base.color.r, 1.0f, 1e-5f);
  EXPECT_NEAR(lights.direct_lights[0].base.color.g, 0.2140f, 1e-4f);
  EXPECT_NEAR(lights.direct_lights[0].base.color.b, 0.0f, 1e-5f);
}

// Without a range of its own a light ends where nobody sees it any more.
WIESEL_TEST(LightShinesUntilItIsTooFaint) {
  LightPoint light;
  light.base.color = {1.0f, 0.5f, 0.0f};
  float range = ShineRange(light);
  float left = 1.0f / (light.constant + light.linear * range +
                       light.exp * range * range);
  EXPECT_NEAR(left, 0.0002f, 1e-6f);
  light.base.density = 4.0f;
  EXPECT_TRUE(ShineRange(light) > range);
  light.base.density = 0.0f;
  EXPECT_NEAR(ShineRange(light), 0.0f, 0.0f);
  light.range = 7.0f;
  EXPECT_NEAR(ShineRange(light), 7.0f, 0.0f);
}

// Ray traced shadows only have room for the first ones.
WIESEL_TEST(PointLightsThatCastShadowsComeFirst) {
  LightGatherer gatherer;
  for (int i = 0; i < 6; i++) {
    LightPoint light = PointWithDensity(static_cast<float>(i));
    light.cast_shadows = i % 2;
    gatherer.AddPoint(light, {0, 0, 0});
  }
  LightsUniformData lights;
  std::vector<LightPoint> points;
  gatherer.Write(lights, points);
  std::vector<float> order;
  for (const LightPoint& point : points) {
    order.push_back(point.base.density);
  }
  EXPECT_TRUE(order == (std::vector<float>{1, 3, 5, 0, 2, 4}));
}

WIESEL_TEST(ShiningParticlesAreLightsOfTheScene) {
  Scene scene;
  auto* particles = scene.GetSystem<ParticleSystem>();
  EXPECT_TRUE(particles != nullptr);
  auto effect = std::make_shared<ParticleEffectData>();
  effect->lights.enabled = true;
  effect->lights.range = 3.0f;
  effect->main.start_color = ParticleColor::Constant({1.0f, 0.5f, 0.0f, 1.0f});
  Entity entity = scene.CreateEntity("sparks");
  entity.AddComponent<ParticleEmitterComponent>().play_on_start = false;
  ParticleEmitter* emitter = particles->GetEmitter(scene, entity.handle());
  emitter->SetEffect(effect);
  emitter->Emit(4);

  LightGatherer gatherer;
  LightsUniformData lights;
  std::vector<LightPoint> points;
  gatherer.Add(scene);
  gatherer.Write(lights, points);
  EXPECT_TRUE(points.empty());
  gatherer.AddParticlesOf(scene);
  gatherer.Write(lights, points);
  EXPECT_TRUE(points.size() == 4);
  EXPECT_NEAR(points[0].range, 3.0f, 1e-6f);
  EXPECT_TRUE(points[0].cast_shadows == 0);
  EXPECT_NEAR(points[0].base.color.y, SrgbToLinear(glm::vec3(0.5f)).y, 1e-5f);
}
