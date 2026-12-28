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
#include "scene/w_entity.h"
#include "scene/w_scene.h"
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
  EXPECT_NEAR(camera.viewport_size.x, 1280.0f, 0.0f);
}
