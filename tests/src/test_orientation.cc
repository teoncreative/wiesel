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
#include "scene/w_components.h"
#include "w_test.h"

using namespace wiesel;

namespace {

void ExpectSameRotation(const glm::mat4& a, const glm::mat4& b) {
  for (int column = 0; column < 3; column++) {
    for (int row = 0; row < 3; row++) {
      EXPECT_NEAR(a[column][row], b[column][row], 1e-4f);
    }
  }
}

glm::mat4 Turn(float degrees, const glm::vec3& axis) {
  return glm::rotate(glm::mat4(1.0f), glm::radians(degrees), axis);
}

void ExpectVector(const glm::vec3& v, float x, float y, float z) {
  EXPECT_NEAR(v.x, x, 1e-4f);
  EXPECT_NEAR(v.y, y, 1e-4f);
  EXPECT_NEAR(v.z, z, 1e-4f);
}

}  // namespace

// Roll first, around the object's forward, then pitch, then yaw around up.
WIESEL_TEST(EulerAnglesAreYawTimesPitchTimesRoll) {
  const glm::vec3 cases[] = {{30, 0, 0},    {0, 135, 0},    {0, 0, -60},
                             {20, 45, 70},  {-75, 200, 10}, {56, 45, 0},
                             {10, -20, 170}};
  for (const glm::vec3& angles : cases) {
    glm::mat4 expected = Turn(angles.y, {0, 1, 0}) * Turn(angles.x, {1, 0, 0}) *
                         Turn(angles.z, {0, 0, 1});
    ExpectSameRotation(math::EulerToMatrix(angles), expected);
    ExpectSameRotation(glm::toMat4(math::EulerToQuat(angles)), expected);
  }
}

// What the order is for: rolling a projectile that has been turned keeps it
// pointing where it was turned to.
WIESEL_TEST(RollKeepsTheForwardAxis) {
  glm::mat4 turned = math::EulerToMatrix({0, 90, 0});
  ExpectVector(glm::vec3(turned[2]), 1, 0, 0);

  glm::mat4 rolled = math::EulerToMatrix({0, 90, 90});
  ExpectVector(glm::vec3(rolled[2]), 1, 0, 0);
  // And it did roll: its up axis now lies flat.
  EXPECT_NEAR(rolled[1].y, 0.0f, 1e-4f);

  glm::mat4 aimed = math::EulerToMatrix({-20, 45, 0});
  glm::mat4 spun = math::EulerToMatrix({-20, 45, 133});
  ExpectVector(glm::vec3(spun[2]), aimed[2].x, aimed[2].y, aimed[2].z);
}

// Angles read back from a rotation may differ from the ones that made it,
// but they have to make the same rotation again.
WIESEL_TEST(AnglesReadFromARotationRebuildIt) {
  int checked = 0;
  for (float pitch = -180.0f; pitch <= 180.0f; pitch += 30.0f) {
    for (float yaw = -180.0f; yaw <= 180.0f; yaw += 45.0f) {
      for (float roll = -180.0f; roll <= 180.0f; roll += 45.0f) {
        glm::mat4 rotation = math::EulerToMatrix({pitch, yaw, roll});
        glm::vec3 back = math::MatrixToEuler(rotation);
        ExpectSameRotation(math::EulerToMatrix(back), rotation);
        glm::vec3 from_quat = math::QuatToEuler(glm::quat_cast(rotation));
        ExpectSameRotation(math::EulerToMatrix(from_quat), rotation);
        checked++;
      }
    }
  }
  EXPECT_TRUE(checked > 500);
}

// Looking straight up or down, yaw and roll turn around the same axis.
WIESEL_TEST(StraightUpAndDownStillRebuild) {
  const glm::vec3 cases[] = {{90, 0, 0},   {-90, 0, 0},     {90, 30, 0},
                             {90, 30, 50}, {-90, -120, 75}, {89.9999f, 10, 20}};
  for (const glm::vec3& angles : cases) {
    glm::mat4 rotation = math::EulerToMatrix(angles);
    glm::vec3 back = math::MatrixToEuler(rotation);
    EXPECT_TRUE(!std::isnan(back.x) && !std::isnan(back.y) &&
                !std::isnan(back.z));
    ExpectSameRotation(math::EulerToMatrix(back), rotation);
  }
}

WIESEL_TEST(AnglesOfATransformIgnoreItsScaleAndPlace) {
  glm::vec3 angles = {20, 45, 70};
  glm::mat4 rotation = math::EulerToMatrix(angles);
  glm::mat4 transform = glm::translate(glm::mat4(1.0f), {1, 2, 3}) * rotation *
                        glm::scale(glm::mat4(1.0f), {2.0f, 0.5f, 3.0f});
  glm::vec3 back = math::MatrixToEuler(transform);
  EXPECT_NEAR(back.x, angles.x, 1e-3f);
  EXPECT_NEAR(back.y, angles.y, 1e-3f);
  EXPECT_NEAR(back.z, angles.z, 1e-3f);
}

// The same turn through the transform: around its own axis, or its parent's.
WIESEL_TEST(TransformTurnsAroundItsOwnOrItsParentsAxis) {
  TransformComponent transform;
  transform.SetRotation(0, 90, 0);

  // Rolling around its own forward leaves it facing +X.
  transform.Rotate({0, 0, 1}, 90.0f, TransformComponent::Space::Local);
  glm::mat4 rolled = math::EulerToMatrix(transform.GetRotation());
  ExpectVector(glm::vec3(rolled[2]), 1, 0, 0);
  EXPECT_NEAR(rolled[1].y, 0.0f, 1e-4f);
  EXPECT_TRUE(transform.IsChanged());

  // Turning around the world's up swings that forward around to -Z.
  transform.Rotate({0, 1, 0}, 90.0f, TransformComponent::Space::World);
  glm::mat4 swung = math::EulerToMatrix(transform.GetRotation());
  ExpectVector(glm::vec3(swung[2]), 0, 0, -1);

  // Local and world differ once the object is turned: its own up is flat.
  TransformComponent other;
  other.SetRotation(0, 90, 90);
  other.Rotate({0, 1, 0}, 90.0f, TransformComponent::Space::Local);
  glm::mat4 local = math::EulerToMatrix(other.GetRotation());
  EXPECT_TRUE(std::abs(local[2].y) > 0.9f);
}

// --- Normals under a transform ---

namespace {

// A surface through the origin spanned by two directions, and its normal.
struct Surface {
  glm::vec3 a;
  glm::vec3 b;
  glm::vec3 normal;
};

Surface Tilted() {
  Surface surface;
  surface.a = glm::normalize(glm::vec3(1.0f, 0.5f, 0.0f));
  surface.b = glm::normalize(glm::vec3(0.0f, 0.3f, 1.0f));
  surface.normal = glm::normalize(glm::cross(surface.a, surface.b));
  return surface;
}

// How far the carried normal is from perpendicular to the carried surface.
float Lean(const glm::mat4& transform, const glm::mat3& normal_matrix) {
  Surface surface = Tilted();
  glm::vec3 a = glm::normalize(glm::mat3(transform) * surface.a);
  glm::vec3 b = glm::normalize(glm::mat3(transform) * surface.b);
  glm::vec3 normal = glm::normalize(normal_matrix * surface.normal);
  return std::max(std::abs(glm::dot(normal, a)), std::abs(glm::dot(normal, b)));
}

}  // namespace

WIESEL_TEST(NormalsStayPerpendicularUnderUnevenScale) {
  // A turned parent over a child stretched along one axis.
  glm::mat4 transform = math::EulerToMatrix({20, 45, 70}) *
                        glm::scale(glm::mat4(1.0f), {3.0f, 0.4f, 1.0f});

  EXPECT_NEAR(Lean(transform, math::NormalMatrix(transform)), 0.0f, 1e-4f);
  // The linear part alone, which the renderer used before, leans visibly.
  EXPECT_TRUE(Lean(transform, glm::mat3(transform)) > 0.1f);

  // With an even scale both agree.
  glm::mat4 even = math::EulerToMatrix({20, 45, 70}) *
                   glm::scale(glm::mat4(1.0f), glm::vec3(2.5f));
  EXPECT_NEAR(Lean(even, math::NormalMatrix(even)), 0.0f, 1e-4f);
  EXPECT_NEAR(Lean(even, glm::mat3(even)), 0.0f, 1e-4f);
}

WIESEL_TEST(MirroredMeshKeepsItsNormalOnTheOutside) {
  glm::mat4 mirrored = glm::scale(glm::mat4(1.0f), {-1.0f, 2.0f, 1.0f});
  EXPECT_NEAR(Lean(mirrored, math::NormalMatrix(mirrored)), 0.0f, 1e-4f);
  // A normal along the mirrored axis flips with the surface it sits on.
  glm::vec3 normal = math::NormalMatrix(mirrored) * glm::vec3(1, 0, 0);
  EXPECT_TRUE(normal.x < 0.0f);
}

WIESEL_TEST(FlattenedMeshStillHasFiniteNormals) {
  glm::mat4 flat = glm::scale(glm::mat4(1.0f), {1.0f, 0.0f, 1.0f});
  glm::mat3 normal_matrix = math::NormalMatrix(flat);
  for (int column = 0; column < 3; column++) {
    for (int row = 0; row < 3; row++) {
      EXPECT_TRUE(std::isfinite(normal_matrix[column][row]));
    }
  }
}

WIESEL_TEST(TransformCachesTheNormalMatrix) {
  glm::mat4 transform = math::EulerToMatrix({0, 30, 0}) *
                        glm::scale(glm::mat4(1.0f), {1.0f, 4.0f, 1.0f});
  TransformComponent component;
  component.SetTransformMatrix(transform);
  EXPECT_NEAR(Lean(transform, component.GetNormalMatrix()), 0.0f, 1e-4f);
}
