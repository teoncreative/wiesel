//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "math/w_math.h"
#include "rendering/w_camera.h"
#include "w_test.h"

using namespace wiesel;

namespace {

// A camera the way the engine sets one up, placed by a world transform.
CameraComponent MakeCamera(ProjectionMode mode, const glm::mat4& world) {
  CameraComponent camera;
  camera.projection_mode = mode;
  camera.field_of_view = 60.0f;
  camera.ortho_size = 5.0f;
  camera.aspect_ratio = 16.0f / 9.0f;
  camera.near_plane = 0.1f;
  camera.far_plane = 100.0f;
  camera.UpdateProjection();
  camera.UpdateView(world);
  return camera;
}

math::Ray RayThrough(const CameraComponent& camera, glm::vec2 point) {
  return math::ViewPointToRay(camera.inv_view_matrix, camera.inv_projection,
                              point);
}

float DistanceToRay(const math::Ray& ray, const glm::vec3& point) {
  glm::vec3 to_point = point - ray.origin;
  return glm::length(to_point -
                     ray.direction * glm::dot(to_point, ray.direction));
}

const ProjectionMode kModes[] = {ProjectionMode::Perspective,
                                 ProjectionMode::Orthographic};

}  // namespace

WIESEL_TEST(CenterRayRunsAlongTheCameraForward) {
  for (ProjectionMode mode : kModes) {
    CameraComponent camera = MakeCamera(mode, glm::mat4(1.0f));
    math::Ray ray = RayThrough(camera, {0.5f, 0.5f});
    // The engine looks along +Z.
    EXPECT_NEAR(ray.direction.x, 0.0f, 1e-4f);
    EXPECT_NEAR(ray.direction.y, 0.0f, 1e-4f);
    EXPECT_NEAR(ray.direction.z, 1.0f, 1e-4f);
    // It starts on the near plane.
    EXPECT_NEAR(ray.origin.z, 0.1f, 1e-3f);
  }
}

// (0, 0) is the top left of the view: up and to the left in the world for a
// camera that is not rotated.
WIESEL_TEST(ViewCornersPointTheRightWay) {
  CameraComponent perspective =
      MakeCamera(ProjectionMode::Perspective, glm::mat4(1.0f));
  math::Ray top_left = RayThrough(perspective, {0.0f, 0.0f});
  EXPECT_TRUE(top_left.direction.x < -0.1f);
  EXPECT_TRUE(top_left.direction.y > 0.1f);
  math::Ray bottom_right = RayThrough(perspective, {1.0f, 1.0f});
  EXPECT_TRUE(bottom_right.direction.x > 0.1f);
  EXPECT_TRUE(bottom_right.direction.y < -0.1f);

  // An orthographic view is ortho_size high from its center, and its rays
  // all run the same way.
  CameraComponent ortho =
      MakeCamera(ProjectionMode::Orthographic, glm::mat4(1.0f));
  math::Ray corner = RayThrough(ortho, {0.0f, 0.0f});
  EXPECT_NEAR(corner.origin.x, -5.0f * 16.0f / 9.0f, 1e-3f);
  EXPECT_NEAR(corner.origin.y, 5.0f, 1e-3f);
  EXPECT_NEAR(corner.direction.z, 1.0f, 1e-4f);
}

WIESEL_TEST(WorldPointAndItsRayAgree) {
  // Away from the origin and turned, so nothing lines up by accident.
  glm::mat4 world =
      glm::translate(glm::mat4(1.0f), {3.0f, 12.0f, -7.0f}) *
      glm::toMat4(math::EulerToQuat(glm::vec3(56.0f, 45.0f, 0.0f)));
  for (ProjectionMode mode : kModes) {
    CameraComponent camera = MakeCamera(mode, world);
    glm::vec3 forward = glm::vec3(world[2]);
    glm::vec3 right = glm::vec3(world[0]);
    glm::vec3 up = glm::vec3(world[1]);
    glm::vec3 target =
        glm::vec3(world[3]) + forward * 20.0f + right * 2.5f - up * 1.5f;

    glm::vec3 point =
        math::WorldToViewPoint(camera.view_matrix, camera.projection, target);
    EXPECT_NEAR(point.z, 20.0f, 1e-3f);
    EXPECT_TRUE(point.x > 0.5f && point.x < 1.0f);
    // Below the center of the view is further down the screen.
    EXPECT_TRUE(point.y > 0.5f && point.y < 1.0f);

    math::Ray ray = RayThrough(camera, glm::vec2(point));
    EXPECT_NEAR(DistanceToRay(ray, target), 0.0f, 1e-2f);
    EXPECT_TRUE(glm::dot(target - ray.origin, ray.direction) > 0.0f);
  }
}

WIESEL_TEST(PointBehindTheCameraHasNegativeDepth) {
  CameraComponent camera =
      MakeCamera(ProjectionMode::Perspective, glm::mat4(1.0f));
  glm::vec3 point = math::WorldToViewPoint(camera.view_matrix,
                                           camera.projection, {0, 0, -4.0f});
  EXPECT_NEAR(point.z, -4.0f, 1e-4f);
}
