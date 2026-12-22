//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//
// Ribbons are built on the CPU each frame, for particle trails and for line
// renderers alike, so their shape can be checked without a GPU.

#include <nlohmann/json.hpp>

#include "particles/w_line_renderer.h"
#include "particles/w_ribbon.h"
#include "particles/w_trail.h"
#include "scene/w_component_registry.h"
#include "scene/w_entity.h"
#include "scene/w_scene.h"
#include "w_test.h"

using namespace wiesel;

namespace {

RibbonNode Node(const glm::vec3& position, float u, float half_width) {
  RibbonNode node;
  node.position = position;
  node.u = u;
  node.half_width = half_width;
  return node;
}

}  // namespace

// Seen from above, a ribbon running along Z spreads along X.
WIESEL_TEST(RibbonTurnsItsFlatSideToTheEye) {
  std::vector<RibbonNode> nodes = {Node({0.0f, 0.0f, 0.0f}, 0.0f, 0.5f),
                                   Node({0.0f, 0.0f, 4.0f}, 1.0f, 0.25f)};
  std::vector<RibbonVertex> vertices;
  AppendRibbon(nodes, {0.0f, 10.0f, 2.0f}, vertices);

  // One segment: two triangles.
  EXPECT_TRUE(vertices.size() == 6);
  for (const RibbonVertex& vertex : vertices) {
    EXPECT_NEAR(vertex.position.y, 0.0f, 1e-5f);
    float half_width = vertex.uv.x < 0.5f ? 0.5f : 0.25f;
    EXPECT_NEAR(std::abs(vertex.position.x), half_width, 1e-5f);
    EXPECT_NEAR(vertex.position.z, vertex.uv.x * 4.0f, 1e-5f);
    EXPECT_TRUE(vertex.uv.y == 0.0f || vertex.uv.y == 1.0f);
  }

  // The two triangles share the diagonal and cover both sides.
  EXPECT_NEAR(vertices[0].position.x + vertices[1].position.x, 0.0f, 1e-5f);
}

WIESEL_TEST(RibbonNeedsTwoNodes) {
  std::vector<RibbonNode> nodes = {Node({0.0f, 0.0f, 0.0f}, 0.0f, 0.5f)};
  std::vector<RibbonVertex> vertices;
  AppendRibbon(nodes, {0.0f, 10.0f, 0.0f}, vertices);
  EXPECT_TRUE(vertices.empty());

  // Three nodes make two segments.
  nodes.push_back(Node({0.0f, 0.0f, 1.0f}, 0.5f, 0.5f));
  nodes.push_back(Node({0.0f, 0.0f, 2.0f}, 1.0f, 0.5f));
  AppendRibbon(nodes, {0.0f, 10.0f, 0.0f}, vertices);
  EXPECT_TRUE(vertices.size() == 12);
}

// Points sit in the entity's space unless the line says otherwise.
WIESEL_TEST(LinePointsFollowTheEntity) {
  LineRendererComponent line;
  line.points = {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 2.0f}};
  glm::mat4 to_world = glm::translate(glm::mat4(1.0f), {10.0f, 0.0f, 0.0f});

  std::vector<RibbonNode> nodes;
  BuildLineRibbon(line, to_world, nodes);
  EXPECT_TRUE(nodes.size() == 2);
  EXPECT_NEAR(nodes[0].position.x, 10.0f, 1e-5f);
  EXPECT_NEAR(nodes[1].position.z, 2.0f, 1e-5f);

  line.world_space = true;
  BuildLineRibbon(line, to_world, nodes);
  EXPECT_NEAR(nodes[0].position.x, 0.0f, 1e-5f);
}

WIESEL_TEST(LineWidthColorAndTextureRunAlongItsLength) {
  LineRendererComponent line;
  line.width = 2.0f;
  line.tint = {1.0f, 0.5f, 1.0f, 1.0f};
  line.width_over_length = ParticleCurve(1.0f, 0.0f);
  line.color_over_length =
      ParticleGradient(glm::vec4(1.0f), glm::vec4(1.0f, 1.0f, 1.0f, 0.0f));
  // Uneven spacing: along is by distance, not by point index.
  line.points = {{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 4.0f}};

  std::vector<RibbonNode> nodes;
  BuildLineRibbon(line, glm::mat4(1.0f), nodes);
  EXPECT_TRUE(nodes.size() == 3);
  EXPECT_NEAR(nodes[0].u, 0.0f, 1e-5f);
  EXPECT_NEAR(nodes[1].u, 0.25f, 1e-5f);
  EXPECT_NEAR(nodes[2].u, 1.0f, 1e-5f);
  EXPECT_NEAR(nodes[0].half_width, 1.0f, 0.02f);
  EXPECT_NEAR(nodes[2].half_width, 0.0f, 0.02f);
  EXPECT_NEAR(nodes[0].color.g, 0.5f, 1e-4f);
  EXPECT_NEAR(nodes[2].color.a, 0.0f, 0.02f);

  // Tiled, the coordinate counts repeats instead: 4 units at 2 per repeat.
  line.texture_tiling = 2.0f;
  BuildLineRibbon(line, glm::mat4(1.0f), nodes);
  EXPECT_NEAR(nodes[2].u, 2.0f, 1e-5f);
}

WIESEL_TEST(LineLoopsAndSkipsRepeatedPoints) {
  LineRendererComponent line;
  line.points = {{0.0f, 0.0f, 0.0f},
                 {1.0f, 0.0f, 0.0f},
                 {1.0f, 0.0f, 0.0f},
                 {1.0f, 0.0f, 1.0f}};
  std::vector<RibbonNode> nodes;
  BuildLineRibbon(line, glm::mat4(1.0f), nodes);
  EXPECT_TRUE(nodes.size() == 3);

  line.loop = true;
  BuildLineRibbon(line, glm::mat4(1.0f), nodes);
  EXPECT_TRUE(nodes.size() == 4);
  EXPECT_NEAR(glm::distance(nodes.front().position, nodes.back().position),
              0.0f, 1e-6f);

  // A single point, or all points in one place, is no line.
  line.loop = false;
  line.points = {{2.0f, 2.0f, 2.0f}, {2.0f, 2.0f, 2.0f}};
  BuildLineRibbon(line, glm::mat4(1.0f), nodes);
  EXPECT_TRUE(nodes.empty());
}

WIESEL_TEST(LineRendererSurvivesSerialization) {
  Scene scene;
  Entity entity = scene.CreateEntity("line");
  auto& line = entity.AddComponent<LineRendererComponent>();
  line.loop = true;
  line.world_space = true;
  line.width = 0.75f;
  line.tint = {0.1f, 0.2f, 0.3f, 0.4f};
  line.texture_tiling = 1.5f;
  line.glow = 0.8f;
  line.blend_mode = ParticleBlendMode::Additive;
  line.width_over_length = ParticleCurve(1.0f, 0.25f);
  line.color_over_length =
      ParticleGradient(glm::vec4(1.0f), glm::vec4(0.0f, 0.0f, 1.0f, 1.0f));
  line.points = {{1.0f, 2.0f, 3.0f}, {4.0f, 5.0f, 6.0f}, {7.0f, 8.0f, 9.0f}};

  nlohmann::json j;
  ComponentRegistry::SerializeAll(entity, j);
  EXPECT_TRUE(j.contains("LineRenderer"));

  Entity copy = scene.CreateEntity("copy");
  nlohmann::json only;
  only["LineRenderer"] = j["LineRenderer"];
  ComponentRegistry::DeserializeAll(copy, only, &scene);
  EXPECT_TRUE(copy.HasComponent<LineRendererComponent>());
  auto& loaded = copy.GetComponent<LineRendererComponent>();
  EXPECT_TRUE(loaded.loop);
  EXPECT_TRUE(loaded.world_space);
  EXPECT_NEAR(loaded.width, 0.75f, 1e-6f);
  EXPECT_NEAR(loaded.tint.a, 0.4f, 1e-6f);
  EXPECT_NEAR(loaded.texture_tiling, 1.5f, 1e-6f);
  EXPECT_NEAR(loaded.glow, 0.8f, 1e-6f);
  EXPECT_TRUE(loaded.blend_mode == ParticleBlendMode::Additive);
  EXPECT_NEAR(loaded.width_over_length.EvaluateExact(1.0f), 0.25f, 1e-5f);
  EXPECT_NEAR(loaded.color_over_length.EvaluateExact(1.0f).r, 0.0f, 1e-5f);
  EXPECT_TRUE(loaded.points.size() == 3);
  EXPECT_NEAR(loaded.points[2].y, 8.0f, 1e-6f);
}

// --- Trails fed through a handle ---

namespace {

TrailSettings ShortTrail() {
  TrailSettings settings;
  settings.lifetime = 1.0f;
  settings.min_distance = 0.5f;
  settings.max_points = 8;
  return settings;
}

TrailHandle BeginTrail(TrailSet& trails,
                       const TrailSettings& settings = ShortTrail()) {
  return trails.Begin(AssetHandle{}, settings, 1.0f, glm::vec4(1.0f));
}

const TrailSet::Trail* Only(const TrailSet& trails) {
  const TrailSet::Trail* found = nullptr;
  trails.ForEach([&](const TrailSet::Trail& trail) { found = &trail; });
  return found;
}

}  // namespace

WIESEL_TEST(TrailStoresAPointPerMinimumDistance) {
  TrailSet trails;
  TrailHandle handle = BeginTrail(trails);
  // A fixed tick moving 0.2 a step: a point every third step.
  for (int step = 0; step <= 10; step++) {
    trails.Append(handle, {0.2f * static_cast<float>(step), 0, 0});
    trails.Update(0.01f);
  }
  const TrailSet::Trail* trail = Only(trails);
  EXPECT_TRUE(trail != nullptr);
  if (!trail) {
    return;
  }
  EXPECT_TRUE(trail->count() == 4);
  EXPECT_NEAR(trail->position(0).x, 1.8f, 1e-4f);
  EXPECT_NEAR(trail->position(3).x, 0.0f, 1e-4f);
  // The head is where the trail was last moved to, ahead of the points.
  EXPECT_NEAR(trail->head.x, 2.0f, 1e-4f);

  std::vector<RibbonNode> nodes;
  trails.BuildNodes(*trail, nodes);
  EXPECT_TRUE(nodes.size() == 5);
  EXPECT_NEAR(nodes.front().position.x, 2.0f, 1e-4f);
  EXPECT_NEAR(nodes.front().u, 0.0f, 1e-6f);
  // Older further back.
  EXPECT_TRUE(nodes.back().u > nodes[1].u);
}

WIESEL_TEST(TrailKeepsItsNewestPointsAtTheCap) {
  TrailSet trails;
  TrailSettings settings = ShortTrail();
  settings.lifetime = 100.0f;
  TrailHandle handle = BeginTrail(trails, settings);
  for (int step = 0; step < 20; step++) {
    trails.Append(handle, {static_cast<float>(step), 0, 0});
  }
  const TrailSet::Trail* trail = Only(trails);
  EXPECT_TRUE(trail && trail->count() == 8);
  if (trail) {
    EXPECT_NEAR(trail->position(0).x, 19.0f, 1e-4f);
    EXPECT_NEAR(trail->position(7).x, 12.0f, 1e-4f);
  }
}

// The tail of a shot that is over fades where it lies and is then gone.
WIESEL_TEST(StoppedTrailFadesInPlaceAndFreesItself) {
  TrailSet trails;
  TrailHandle handle = BeginTrail(trails);
  for (int step = 0; step < 4; step++) {
    trails.Append(handle, {static_cast<float>(step), 0, 0});
    trails.Update(0.1f);
  }
  trails.Stop(handle);
  EXPECT_TRUE(trails.IsAlive(handle));

  // Moving a stopped trail does nothing.
  trails.Append(handle, {50, 0, 0});
  const TrailSet::Trail* trail = Only(trails);
  EXPECT_TRUE(trail && !trail->has_head);
  EXPECT_TRUE(trail && trail->position(0).x < 4.0f);

  // Points drop off oldest first while the rest stay where they were.
  trails.Update(0.65f);
  trail = Only(trails);
  EXPECT_TRUE(trail && trail->count() == 3);
  if (trail) {
    EXPECT_NEAR(trail->position(0).x, 3.0f, 1e-4f);
  }

  trails.Update(1.0f);
  EXPECT_TRUE(!trails.IsAlive(handle));
  EXPECT_TRUE(trails.live_count() == 0);
}

// A pooled view fires again at once: the new trail must not join the old.
WIESEL_TEST(RecycledTrailSlotDoesNotAnswerToItsOldHandle) {
  TrailSet trails;
  TrailHandle first = BeginTrail(trails);
  trails.Append(first, {0, 0, 0});
  trails.Append(first, {1, 0, 0});
  trails.Clear(first);
  EXPECT_TRUE(!trails.IsAlive(first));

  TrailHandle second = BeginTrail(trails);
  EXPECT_TRUE(second.index == first.index);
  EXPECT_TRUE(!(second == first));
  trails.Append(second, {100, 0, 0});

  // The old handle no longer reaches the slot.
  trails.Append(first, {7, 7, 7});
  trails.Stop(first);
  trails.Clear(first);
  EXPECT_TRUE(trails.IsAlive(second));
  const TrailSet::Trail* trail = Only(trails);
  EXPECT_TRUE(trail && trail->count() == 1);
  if (trail) {
    // Nothing of the first shot is left in it.
    EXPECT_NEAR(trail->position(0).x, 100.0f, 1e-4f);
  }
}

WIESEL_TEST(CrossingTrailsStayApart) {
  TrailSet trails;
  TrailHandle a = BeginTrail(trails);
  TrailHandle b = BeginTrail(trails);
  for (int step = 0; step < 4; step++) {
    trails.Append(a, {static_cast<float>(step), 0, 0});
    trails.Append(b, {0, 0, static_cast<float>(step)});
  }
  int seen = 0;
  trails.ForEach([&](const TrailSet::Trail& trail) {
    seen++;
    bool along_x = trail.position(0).x > 0.5f;
    for (uint32_t i = 0; i < trail.count(); i++) {
      EXPECT_NEAR(along_x ? trail.position(i).z : trail.position(i).x, 0.0f,
                  1e-6f);
    }
  });
  EXPECT_TRUE(seen == 2);
}

// A paused game passes no time, so nothing fades.
WIESEL_TEST(TrailHoldsWhileNoTimePasses) {
  TrailSet trails;
  TrailHandle handle = BeginTrail(trails);
  trails.Append(handle, {0, 0, 0});
  trails.Append(handle, {1, 0, 0});
  trails.Stop(handle);
  for (int frame = 0; frame < 100; frame++) {
    trails.Update(0.0f);
  }
  EXPECT_TRUE(trails.IsAlive(handle));
  const TrailSet::Trail* trail = Only(trails);
  EXPECT_TRUE(trail && trail->count() == 2);
}

// A trail that never moved, or was stopped before it had a point, leaves
// nothing behind.
WIESEL_TEST(EmptyTrailIsGoneWhenStopped) {
  TrailSet trails;
  TrailHandle handle = BeginTrail(trails);
  EXPECT_TRUE(Only(trails) == nullptr);
  trails.Stop(handle);
  EXPECT_TRUE(!trails.IsAlive(handle));

  // A handle that was never given out is ignored.
  trails.Append(TrailHandle{}, {1, 2, 3});
  trails.Stop(TrailHandle{});
  EXPECT_TRUE(!trails.IsAlive(TrailHandle{}));

  trails.ClearAll();
  EXPECT_TRUE(trails.live_count() == 0);
}

// The ribbon ends at the point where the trail's lifetime runs out, between
// the last live point and the one that just expired.
WIESEL_TEST(TrailRibbonEndsWhereItsLifetimeDoes) {
  std::vector<RibbonNode> nodes;
  EXPECT_TRUE(AddTrailNode(nodes, {0, 0, 0}, 0.0f));
  EXPECT_TRUE(AddTrailNode(nodes, {1, 0, 0}, 0.5f));
  // Twice in the same place adds nothing.
  EXPECT_TRUE(AddTrailNode(nodes, {1, 0, 0}, 0.6f));
  EXPECT_TRUE(nodes.size() == 2);
  // Halfway between 0.5 and 1.5 the lifetime is over.
  EXPECT_TRUE(!AddTrailNode(nodes, {3, 0, 0}, 1.5f));
  EXPECT_TRUE(nodes.size() == 3);
  EXPECT_NEAR(nodes.back().position.x, 2.0f, 1e-4f);
  EXPECT_NEAR(nodes.back().u, 1.0f, 1e-6f);
}
