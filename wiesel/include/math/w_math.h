
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#pragma once

#include "w_pch.h"

namespace wiesel::math {
// A rotation is held as Euler angles in degrees: x is pitch, y is yaw, z is
// roll. Roll turns around the object's own forward axis, pitch then tilts
// that, and yaw turns the result around the up axis. As a matrix this is
// Ry * Rx * Rz. Everything that reads or writes such angles goes through
// these four, so the convention lives in one place.
glm::quat EulerToQuat(const glm::vec3& degrees);
glm::mat4 EulerToMatrix(const glm::vec3& degrees);
glm::vec3 QuatToEuler(const glm::quat& rotation);
// Of the rotation in a transform. Its scale and translation are ignored.
glm::vec3 MatrixToEuler(const glm::mat4& transform);

// Splits the linear part of a transform into a rotation, as Euler angles in
// degrees, and a scale per axis. A transform that mirrors comes out with a
// negative x scale. Shear, which a rotation and a scale cannot hold, is
// dropped: it appears under a parent that is both rotated and scaled
// unevenly.
void DecomposeLinear(const glm::mat3& linear, glm::vec3& rotation,
                     glm::vec3& scale);

// The matrix that carries a mesh's normals under a transform: the inverse
// transpose of its linear part. Unlike the linear part itself it keeps them
// perpendicular to the surface when the scale differs per axis. The result
// is not normalized. A transform that flattens the mesh has no inverse; its
// normals then follow the linear part.
glm::mat3 NormalMatrix(const glm::mat4& transform);

// A vector at length 1, or the fallback when it is too short to have one.
glm::vec3 Direction(const glm::vec3& v, const glm::vec3& fallback);

// The shortest turn from one direction to another.
glm::quat Swing(const glm::vec3& from, const glm::vec3& to);

struct Ray {
  glm::vec3 origin{0.0f};
  glm::vec3 direction{0.0f, 0.0f, 1.0f};  // normalized
};

// The world ray a camera sees through a point of its view, starting on the
// near plane. `point` runs from (0, 0) at the top left of the view to (1, 1)
// at the bottom right.
Ray ViewPointToRay(const glm::mat4& inv_view, const glm::mat4& inv_projection,
                   const glm::vec2& point);

// Where a world position shows in a camera's view: x and y as above, z the
// distance in front of the camera, negative behind it.
glm::vec3 WorldToViewPoint(const glm::mat4& view, const glm::mat4& projection,
                           const glm::vec3& world);
}