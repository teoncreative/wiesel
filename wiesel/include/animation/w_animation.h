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

#include <optional>

#include "w_pch.h"

namespace wiesel {

#define WIESEL_MAX_BONES 256
#define WIESEL_MAX_BONE_INFLUENCE 4

// ---- Poses ----

// Place, turn and size of a node inside its parent, or inside the model.
struct NodeTransform {
  glm::vec3 position = glm::vec3(0.0f);
  glm::quat rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
  glm::vec3 scale = glm::vec3(1.0f);

  static NodeTransform FromMatrix(const glm::mat4& matrix);
  glm::mat4 ToMatrix() const;
};

// ---- Skeleton ----

struct BoneInfo {
  std::string name;
  int32_t parent_index = -1;  // -1 = root bone
  glm::mat4 inverse_bind_matrix = glm::mat4(1.0f);
};

struct Skeleton {
  std::vector<BoneInfo> bones;
  std::unordered_map<std::string, int32_t> bone_name_to_index;

  int32_t FindBone(const std::string& name) const {
    auto it = bone_name_to_index.find(name);
    return it != bone_name_to_index.end() ? it->second : -1;
  }
};

// ---- Node Hierarchy ----

struct NodeInfo {
  std::string name;
  int32_t parent_index = -1;
  glm::mat4 local_transform = glm::mat4(1.0f);
  std::vector<int32_t> mesh_indices;
  std::vector<int32_t> children;
  int32_t bone_index = -1;  // index into Skeleton::bones, or -1
  // Where it is in the neutral stance of the model, if that is not where
  // local_transform has it. See ReferencePose.
  std::optional<NodeTransform> reference;
};

std::string PlainNodeName(const std::string& name);

struct NodeHierarchy {
  std::vector<NodeInfo> nodes;
  int32_t root_index = 0;
  std::unordered_map<std::string, int32_t> node_name_to_index;
  // The same without what differs between tools, see PlainNodeName. A name
  // that two nodes share then is -1.
  std::unordered_map<std::string, int32_t> plain_name_to_index;

  // Call when all nodes are there.
  void IndexPlainNames();

  // A name that is not found as it is may differ by a namespace, by case and
  // by separators, so "LeftArm" finds "mixamorig:left_arm".
  int32_t FindNode(const std::string& name) const;

  // Get accumulated world transform for a node by walking up the parent chain
  glm::mat4 GetWorldTransform(int32_t node_index) const {
    glm::mat4 transform = glm::mat4(1.0f);
    int32_t idx = node_index;
    while (idx >= 0 && idx < static_cast<int32_t>(nodes.size())) {
      transform = nodes[idx].local_transform * transform;
      idx = nodes[idx].parent_index;
    }
    return transform;
  }

  // Same as GetWorldTransform but stops before the root node's transform
  glm::mat4 GetWorldTransformExcludingRoot(int32_t node_index) const {
    glm::mat4 transform = glm::mat4(1.0f);
    int32_t idx = node_index;
    while (idx >= 0 && idx < static_cast<int32_t>(nodes.size()) &&
           idx != root_index) {
      transform = nodes[idx].local_transform * transform;
      idx = nodes[idx].parent_index;
    }
    return transform;
  }
};

// ---- Animation Clips ----

template <typename T>
struct AnimationKey {
  float time;
  T value;
};

// How a node stood in the neutral stance of the model a motion was made for.
struct ChannelRest {
  NodeTransform local;
  // How its parent was turned, and where the node was, in that model.
  glm::quat parent_rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
  glm::vec3 place = glm::vec3(0.0f);
};

// The keys that move one node. What has no keys stays as the model has it.
struct AnimationChannel {
  std::string node_name;
  // Set for motions that came with a model. Lets a model with other
  // proportions or bone axes play them, see BindClip.
  std::optional<ChannelRest> rest;
  std::vector<AnimationKey<glm::vec3>> position_keys;
  std::vector<AnimationKey<glm::quat>> rotation_keys;
  std::vector<AnimationKey<glm::vec3>> scale_keys;
};

struct AnimationClip {
  std::string name;
  float duration = 0.0f;
  float ticks_per_second = 25.0f;
  std::vector<AnimationChannel> channels;
};

// ---- GPU Data ----

struct alignas(16) BoneMatricesUniformData {
  alignas(16) glm::mat4 bone_matrices[WIESEL_MAX_BONES];
};

}  // namespace wiesel
