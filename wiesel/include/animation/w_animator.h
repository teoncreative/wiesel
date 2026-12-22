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

#include <span>

#include "animation/w_animation.h"
#include "w_pch.h"

namespace wiesel {

struct Model;

// A rotation laid over a bone on top of what the animation gave it, in the
// bone's own space. `node` indexes the model's node hierarchy.
struct BonePoseOverride {
  int32_t node = -1;
  glm::quat rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
  // 0 leaves the bone as animated, 1 applies the whole rotation.
  float weight = 1.0f;
};

class Animator {
 public:
  // Evaluate an animation clip at the given time.
  // Writes bone_matrices (for skinning) and node_transforms (global transform per node).
  static void Evaluate(const Model& model, const AnimationClip& clip,
                       float time, std::vector<glm::mat4>& bone_matrices,
                       std::vector<glm::mat4>& node_transforms);

  // Blend two sets of node transforms using TRS decompose-lerp-recompose,
  // then recompute bone skinning matrices from the blended node transforms.
  // t=0 gives fully 'a', t=1 gives fully 'b'.
  static void BlendAndSkin(const Model& model,
                           const std::vector<glm::mat4>& node_a,
                           const std::vector<glm::mat4>& node_b, float t,
                           std::vector<glm::mat4>& out_bone_matrices,
                           std::vector<glm::mat4>& out_node_transforms);

  // Turns bones further than the animation left them and carries that down
  // to everything below, each child keeping its own animated motion.
  // `node_transforms` comes in as the animated pose and leaves as the final
  // one; the skinning matrices of the bones that moved are rebuilt. One
  // override per bone: of two for the same bone the later one counts. The
  // order they are listed in does not matter otherwise.
  static void ApplyOverrides(const Model& model,
                             std::span<const BonePoseOverride> overrides,
                             std::vector<glm::mat4>& node_transforms,
                             std::vector<glm::mat4>& bone_matrices);

 private:
  static glm::vec3 InterpolatePosition(const AnimationChannel& channel,
                                       float time);
  static glm::quat InterpolateRotation(const AnimationChannel& channel,
                                       float time);
  static glm::vec3 InterpolateScale(const AnimationChannel& channel,
                                    float time);
  static glm::mat4 MakeTransform(const glm::vec3& pos, const glm::quat& rot,
                                 const glm::vec3& scale);
};

}  // namespace wiesel
