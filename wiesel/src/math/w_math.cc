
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

namespace wiesel::math {

glm::quat EulerToQuat(const glm::vec3& degrees) {
  glm::vec3 angles = glm::radians(degrees);
  return glm::angleAxis(angles.y, glm::vec3(0.0f, 1.0f, 0.0f)) *
         glm::angleAxis(angles.x, glm::vec3(1.0f, 0.0f, 0.0f)) *
         glm::angleAxis(angles.z, glm::vec3(0.0f, 0.0f, 1.0f));
}

glm::mat4 EulerToMatrix(const glm::vec3& degrees) {
  return glm::toMat4(EulerToQuat(degrees));
}

glm::vec3 QuatToEuler(const glm::quat& rotation) {
  return MatrixToEuler(glm::toMat4(glm::normalize(rotation)));
}

glm::vec3 MatrixToEuler(const glm::mat4& transform) {
  // The axes without their scale. For Ry * Rx * Rz the forward axis is
  // (sin y cos x, -sin x, cos y cos x).
  glm::vec3 right = glm::normalize(glm::vec3(transform[0]));
  glm::vec3 up = glm::normalize(glm::vec3(transform[1]));
  glm::vec3 forward = glm::normalize(glm::vec3(transform[2]));

  glm::vec3 angles;
  angles.x = std::asin(glm::clamp(-forward.y, -1.0f, 1.0f));
  if (std::abs(forward.y) < 0.99999f) {
    angles.y = std::atan2(forward.x, forward.z);
    angles.z = std::atan2(right.y, up.y);
  } else {
    // Straight up or down, yaw and roll turn around the same axis. All of
    // it goes to yaw.
    angles.y = std::atan2(-right.z, right.x);
    angles.z = 0.0f;
  }
  return glm::degrees(angles);
}

void DecomposeLinear(const glm::mat3& linear, glm::vec3& rotation,
                     glm::vec3& scale) {
  glm::vec3 axes[3] = {linear[0], linear[1], linear[2]};
  for (int i = 0; i < 3; i++) {
    scale[i] = glm::length(axes[i]);
    // A flattened axis has no direction of its own left.
    axes[i] = scale[i] > 1e-12f ? axes[i] / scale[i] : glm::vec3(0.0f);
  }
  if (glm::determinant(linear) < 0.0f) {
    scale.x = -scale.x;
    axes[0] = -axes[0];
  }
  // Flattened axes are filled in from the others so a rotation comes out.
  if (scale.x == 0.0f) {
    axes[0] = glm::cross(axes[1], axes[2]);
  }
  if (scale.y == 0.0f) {
    axes[1] = glm::cross(axes[2], axes[0]);
  }
  if (scale.z == 0.0f) {
    axes[2] = glm::cross(axes[0], axes[1]);
  }
  bool has_rotation = glm::dot(axes[0], axes[0]) > 0.5f &&
                      glm::dot(axes[1], axes[1]) > 0.5f &&
                      glm::dot(axes[2], axes[2]) > 0.5f;
  rotation =
      has_rotation
          ? MatrixToEuler(glm::mat4(glm::mat3(axes[0], axes[1], axes[2])))
          : glm::vec3(0.0f);
}

glm::mat3 NormalMatrix(const glm::mat4& transform) {
  glm::mat3 linear(transform);
  if (std::abs(glm::determinant(linear)) < 1e-12f) {
    return linear;
  }
  return glm::transpose(glm::inverse(linear));
}

glm::vec3 Direction(const glm::vec3& v, const glm::vec3& fallback) {
  float length = glm::length(v);
  return length > 1e-6f ? v / length : fallback;
}

glm::quat Swing(const glm::vec3& from, const glm::vec3& to) {
  return glm::normalize(glm::rotation(from, to));
}

Ray ViewPointToRay(const glm::mat4& inv_view, const glm::mat4& inv_projection,
                   const glm::vec2& point) {
  // The projection already flips y for Vulkan, so the top of the view is -1.
  glm::vec2 ndc = point * 2.0f - 1.0f;
  glm::vec4 near_view = inv_projection * glm::vec4(ndc, 0.0f, 1.0f);
  glm::vec4 far_view = inv_projection * glm::vec4(ndc, 1.0f, 1.0f);
  near_view /= near_view.w;
  far_view /= far_view.w;

  Ray ray;
  ray.origin = glm::vec3(inv_view * near_view);
  ray.direction = glm::normalize(glm::vec3(inv_view * far_view) - ray.origin);
  return ray;
}

glm::vec3 WorldToViewPoint(const glm::mat4& view, const glm::mat4& projection,
                           const glm::vec3& world) {
  glm::vec4 in_view = view * glm::vec4(world, 1.0f);
  glm::vec4 clip = projection * in_view;
  glm::vec2 ndc = glm::vec2(clip) / (clip.w != 0.0f ? clip.w : 1.0f);
  return {ndc * 0.5f + 0.5f, in_view.z};
}

}  // namespace wiesel::math