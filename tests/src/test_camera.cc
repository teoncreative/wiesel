//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

// Shadow cascades have to enclose the part of the view volume they are
// picked for, or shadows vanish toward the edges of the screen. The lighting
// shader picks a cascade by view depth against Cascade::SplitDepth.

#include "rendering/w_camera.h"
#include "scene/w_component_registry.h"
#include "scene/w_entity.h"
#include "scene/w_scene.h"
#include "systems/w_canvas_system.h"
#include "w_test.h"
#include "math/w_math.h"

using namespace wiesel;

namespace {

// Where ComputeCascades starts its first slab.
constexpr float kShadowNear = 0.5f;

CameraComponent MakeCamera(ProjectionMode mode) {
  CameraComponent camera;
  camera.projection_mode = mode;
  camera.field_of_view = 60.0f;
  camera.ortho_size = 20.0f;
  camera.aspect_ratio = 16.0f / 9.0f;
  // Looking down at an arena from the side, like a top-down game camera.
  glm::mat4 world =
      glm::translate(glm::mat4(1.0f), {30.0f, 25.0f, -12.0f}) *
      glm::mat4_cast(math::EulerToQuat(glm::vec3(55.0f, -30.0f, 0.0f)));
  camera.UpdateView(world);
  camera.UpdateProjection();
  return camera;
}

// World-space corner of the view volume at a view depth. sx and sy are -1 or 1.
glm::vec3 ViewCorner(const CameraComponent& camera, float sx, float sy,
                     float depth) {
  float half_h = camera.ortho_size;
  if (camera.projection_mode == ProjectionMode::Perspective) {
    half_h = depth * std::tan(glm::radians(camera.field_of_view) * 0.5f);
  }
  float half_w = half_h * camera.aspect_ratio;
  glm::vec4 view(sx * half_w, sy * half_h, depth, 1.0f);
  return glm::vec3(camera.inv_view_matrix * view);
}

// Every corner of each cascade's slab must land inside its shadow volume.
void ExpectCascadesCoverView(ProjectionMode mode) {
  CameraComponent camera = MakeCamera(mode);
  camera.ComputeCascades(glm::normalize(glm::vec3(0.4f, 1.0f, 0.25f)));

  float slab_start = kShadowNear;
  for (const Cascade& cascade : camera.shadow_map_cascades) {
    for (float depth : {slab_start, cascade.SplitDepth}) {
      for (float sx : {-1.0f, 1.0f}) {
        for (float sy : {-1.0f, 1.0f}) {
          glm::vec4 clip = cascade.ViewProjMatrix *
                           glm::vec4(ViewCorner(camera, sx, sy, depth), 1.0f);
          EXPECT_TRUE(std::abs(clip.x) <= 1.001f);
          EXPECT_TRUE(std::abs(clip.y) <= 1.001f);
          EXPECT_TRUE(clip.z >= -0.001f && clip.z <= 1.001f);
        }
      }
    }
    slab_start = cascade.SplitDepth;
  }
}

}  // namespace

WIESEL_TEST(PerspectiveCascadesCoverTheView) {
  ExpectCascadesCoverView(ProjectionMode::Perspective);
}

// These used to be built from a perspective frustum whatever the camera was,
// which left the corners of a wide orthographic view outside the near ones.
WIESEL_TEST(OrthographicCascadesCoverTheView) {
  ExpectCascadesCoverView(ProjectionMode::Orthographic);
}

WIESEL_TEST(CascadeSplitsIncreaseWithDepth) {
  CameraComponent camera = MakeCamera(ProjectionMode::Orthographic);
  camera.ComputeCascades(glm::normalize(glm::vec3(0.4f, 1.0f, 0.25f)));
  float previous = kShadowNear;
  for (const Cascade& cascade : camera.shadow_map_cascades) {
    EXPECT_TRUE(cascade.SplitDepth > previous);
    previous = cascade.SplitDepth;
  }
}

WIESEL_TEST(CamerasTakeTheSizeOfTheWindowUnlessTheSceneHasItsOwn) {
  Scene scene;
  Entity entity = scene.CreateEntity("camera");
  auto& camera = entity.AddComponent<CameraComponent>();
  camera.viewport_size = {1920.0f, 1080.0f};
  camera.view_changed = false;
  scene.FitCameras({1280.0f, 720.0f});
  EXPECT_NEAR(camera.viewport_size.x, 1280.0f, 0.0f);
  EXPECT_NEAR(camera.aspect_ratio, 16.0f / 9.0f, 1e-4f);
  EXPECT_TRUE(camera.view_changed);
  // Nothing to do again, and a minimized window changes nothing.
  camera.view_changed = false;
  scene.FitCameras({1280.0f, 720.0f});
  scene.FitCameras({0.0f, 0.0f});
  EXPECT_TRUE(!camera.view_changed);
  scene.SetRenderResolution({320.0f, 180.0f});
  scene.FitCameras({800.0f, 600.0f});
  EXPECT_NEAR(camera.viewport_size.x, 320.0f, 0.0f);
}

// Whatever the size of the window, the views of a split screen cover all of it
// and no pixel twice.
WIESEL_TEST(ViewsNextToEachOtherShareTheirEdge) {
  const glm::vec4 views[] = {
      {0, 0, 1.0f / 3, 0.5f}, {1.0f / 3, 0, 2.0f / 3, 0.5f}, {0, 0.5f, 1, 0.5f}};
  for (float width : {1280.0f, 1366.0f, 1921.0f, 7.0f}) {
    const glm::vec2 window(width, width - 4.0f);
    float covered = 0;
    CameraComponent camera;
    for (const glm::vec4& view : views) {
      camera.view = view;
      const ViewArea area = camera.AreaIn(window);
      covered += area.size.x * area.size.y;
    }
    EXPECT_NEAR(covered, window.x * window.y, 0.0f);
    camera.view = views[0];
    const ViewArea left = camera.AreaIn(window);
    camera.view = views[1];
    EXPECT_NEAR(camera.AreaIn(window).position.x, left.size.x, 0.0f);
  }
}

WIESEL_TEST(ViewsStayInsideOfTheWindow) {
  CameraComponent camera;
  for (const glm::vec4& view : {glm::vec4(0.75f, -0.5f, 0.5f, 1.0f),
                                glm::vec4(2.0f, 1.0f, 1.0f, 0.0f),
                                glm::vec4(0.5f, 0.5f, -1.0f, 0.0f)}) {
    camera.view = view;
    const ViewArea area = camera.AreaIn({100.0f, 50.0f});
    EXPECT_TRUE(area.position.x >= 0 && area.position.y >= 0);
    EXPECT_TRUE(area.size.x >= 1 && area.size.y >= 1);
    EXPECT_TRUE(area.position.x + area.size.x <= 100);
    EXPECT_TRUE(area.position.y + area.size.y <= 50);
  }
}

WIESEL_TEST(CamerasTakeTheirPartOfTheWindow) {
  Scene scene;
  auto& camera = scene.CreateEntity("camera").AddComponent<CameraComponent>();
  camera.view = {0.5f, 0.0f, 0.5f, 1.0f};
  scene.FitCameras({1280.0f, 720.0f});
  EXPECT_TRUE(camera.viewport_size == glm::vec2(640.0f, 720.0f));
  EXPECT_NEAR(camera.aspect_ratio, 640.0f / 720.0f, 1e-6f);
  EXPECT_TRUE(scene.GetGameViewSize() == glm::vec2(1280.0f, 720.0f));
}

// The saved size is the one of the window, or a camera would shrink with every
// time it is saved.
WIESEL_TEST(ViewSurvivesSavingWithoutShrinking) {
  Scene scene;
  Entity entity = scene.CreateEntity("camera");
  entity.AddComponent<CameraComponent>().view = {0.5f, 0.5f, 0.5f, 0.5f};
  scene.FitCameras({1000.0f, 800.0f});
  const ComponentType& type = *ComponentRegistry::Find<CameraComponent>();
  nlohmann::json saved = *ComponentRegistry::Serialize(entity, type);

  // Into a scene that no window has given a size yet.
  Scene other;
  Entity copy = other.CreateEntity("camera");
  ComponentRegistry::Restore(copy, type, saved, &other);
  const auto& camera = copy.GetComponent<CameraComponent>();
  EXPECT_TRUE(camera.view == glm::vec4(0.5f, 0.5f, 0.5f, 0.5f));
  EXPECT_TRUE(camera.viewport_size == glm::vec2(500.0f, 400.0f));
  EXPECT_TRUE(other.GetGameViewSize() == glm::vec2(1000.0f, 800.0f));
  EXPECT_TRUE(*ComponentRegistry::Serialize(copy, type) == saved);
}

// Two players with a HUD each, and a menu over both.
WIESEL_TEST(CanvasOfACameraLiesOverItsView) {
  Scene scene;
  Entity cameras[2];
  Entity canvases[2];
  Entity documents[2];
  for (int i = 0; i < 2; i++) {
    cameras[i] = scene.CreateEntity("camera");
    cameras[i].AddComponent<CameraComponent>().view = {0.5f * i, 0, 0.5f, 1};
    canvases[i] = scene.CreateEntity("canvas");
    auto& canvas = canvases[i].AddComponent<CanvasComponent>();
    canvas.render_mode = CanvasRenderMode::ScreenSpaceCamera;
    canvas.camera_entity = cameras[i].handle();
    auto& scaler = canvases[i].AddComponent<CanvasScalerComponent>();
    scaler.scale_mode = ScaleMode::ScaleWithScreenSize;
    scaler.reference_resolution = {640.0f, 720.0f};
    documents[i] = scene.CreateEntity("document");
    auto& rect = documents[i].AddComponent<RectangleTransformComponent>();
    rect.size = {1.0f, 1.0f};
    rect.size_mode_x = SizeMode::Percent;
    rect.size_mode_y = SizeMode::Percent;
    scene.LinkEntities(canvases[i].handle(), documents[i].handle());
  }
  Entity menu = scene.CreateEntity("menu");
  menu.AddComponent<CanvasComponent>();

  const glm::vec2 window(2560.0f, 1440.0f);
  CanvasSystem().Update(scene, window);
  const entt::registry& registry = scene.GetRegistry();
  for (int i = 0; i < 2; i++) {
    const auto place =
        CanvasSystem::FindPlace(registry, canvases[i].handle(), window);
    EXPECT_TRUE(place.has_value());
    EXPECT_TRUE(place->area == (ViewArea{{1280.0f * i, 0}, {1280, 1440}}));
    EXPECT_NEAR(place->scale, 2.0f, 1e-6f);
    EXPECT_TRUE(CanvasSystem::FindCanvas(registry, documents[i].handle()) ==
                canvases[i].handle());
    // Both have the whole canvas, in its own units.
    EXPECT_TRUE(documents[i]
                    .GetComponent<RectangleTransformComponent>()
                    .computed_size == glm::vec2(640.0f, 720.0f));
    // The middle of a view is the middle of its canvas.
    EXPECT_TRUE(place->ToCanvas({1280.0f * i + 640.0f, 720.0f}) ==
                glm::vec2(320.0f, 360.0f));
  }
  EXPECT_TRUE(CanvasSystem::FindPlace(registry, menu.handle(), window)->area ==
              (ViewArea{{0, 0}, window}));

  // Gone with its camera, the other one stays.
  cameras[0].GetComponent<CameraComponent>().enabled = false;
  EXPECT_TRUE(!CanvasSystem::FindPlace(registry, canvases[0].handle(), window));
  EXPECT_TRUE(CanvasSystem::FindPlace(registry, canvases[1].handle(), window));
  scene.RemoveEntity(cameras[1]);
  scene.ProcessDestroyQueue();
  EXPECT_TRUE(!CanvasSystem::FindPlace(registry, canvases[1].handle(), window));
}
