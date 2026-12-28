
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "scene/w_components.h"

#include "math/w_math.h"

#include "animation/w_animation.h"
#include "asset/w_asset_manager.h"
#include "rendering/w_mesh.h"
#include "rendering/w_renderer.h"
#include "w_engine.h"

namespace wiesel {

glm::mat4 TransformComponent::GetLocalMatrix() const {
  glm::mat4 rotation = math::EulerToMatrix(rotation_);
  glm::mat4 translation = glm::translate(glm::mat4(1.0f), position_);
  glm::mat4 to_pivot = glm::translate(glm::mat4(1.0f), pivot_);
  glm::mat4 from_pivot = glm::translate(glm::mat4(1.0f), -pivot_);
  glm::mat4 scale = glm::scale(glm::mat4(1.0f), scale_);

  // move to the position, shift to the pivot, rotate and scale, shift back
  return translation * to_pivot * rotation * scale * from_pivot;
}

void TransformComponent::SetLocalMatrix(const glm::mat4& local) {
  glm::mat3 linear(local);
  glm::mat3 current(GetLocalMatrix());
  bool same_linear = true;
  for (int column = 0; column < 3 && same_linear; column++) {
    for (int row = 0; row < 3; row++) {
      if (std::abs(linear[column][row] - current[column][row]) > 1e-5f) {
        same_linear = false;
        break;
      }
    }
  }
  if (!same_linear) {
    math::DecomposeLinear(linear, rotation_, scale_);
  }
  // The local matrix puts the pivot at position + pivot, and the linear
  // part turns around it.
  position_ = glm::vec3(local[3]) - pivot_ + linear * pivot_;
  is_changed_ = true;
}

void TransformComponent::Rotate(const glm::vec3& axis, float degrees,
                                Space space) {
  glm::quat current = math::EulerToQuat(rotation_);
  glm::quat turn = glm::angleAxis(glm::radians(degrees), glm::normalize(axis));
  rotation_ = math::QuatToEuler(space == Space::Local ? current * turn
                                                      : turn * current);
  is_changed_ = true;
}

glm::vec3 TransformComponent::GetForward() {
  return glm::normalize(transform_matrix_[2]);
}

glm::vec3 TransformComponent::GetBackward() {
  return -glm::normalize(transform_matrix_[2]);
}

glm::vec3 TransformComponent::GetLeft() {
  return -glm::normalize(transform_matrix_[0]);
}

glm::vec3 TransformComponent::GetRight() {
  return glm::normalize(transform_matrix_[0]);
}

glm::vec3 TransformComponent::GetUp() {
  return glm::normalize(transform_matrix_[1]);
}

glm::vec3 TransformComponent::GetDown() {
  return -glm::normalize(transform_matrix_[1]);
}

// --- SkeletalAnimRuntime ---

void SkeletalAnimRuntime::SetBoneOverride(int32_t node,
                                          const glm::quat& rotation,
                                          float weight) {
  if (node < 0) {
    return;
  }
  pose_dirty = true;
  for (BonePoseOverride& existing : bone_overrides) {
    if (existing.node == node) {
      existing.rotation = rotation;
      existing.weight = weight;
      return;
    }
  }
  bone_overrides.push_back({node, rotation, weight});
}

void SkeletalAnimRuntime::ClearBoneOverride(int32_t node) {
  size_t before = bone_overrides.size();
  std::erase_if(bone_overrides, [node](const BonePoseOverride& existing) {
    return existing.node == node;
  });
  pose_dirty = pose_dirty || bone_overrides.size() != before;
}

void SkeletalAnimRuntime::ClearBoneOverrides() {
  pose_dirty = pose_dirty || !bone_overrides.empty();
  bone_overrides.clear();
}

void SkeletalAnimRuntime::SetReachTarget(const ReachTarget& target) {
  pose_dirty = true;
  for (ReachTarget& existing : reach_targets) {
    if (existing.name == target.name) {
      existing = target;
      return;
    }
  }
  reach_targets.push_back(target);
}

void SkeletalAnimRuntime::ClearReachTarget(const std::string& name) {
  pose_dirty = pose_dirty || !reach_targets.empty();
  std::erase_if(reach_targets, [&name](const ReachTarget& existing) {
    return name.empty() || existing.name == name;
  });
}

void SkeletalAnimRuntime::SetModel(AssetHandle model) {
  // A fresh runtime, so no field tied to the old model can be forgotten.
  // TOCHECK: keeping the bone buffer across models is unrun on a gpu.
  SkeletalAnimRuntime fresh;
  fresh.model_handle = model;
  fresh.bone_ubo = std::move(bone_ubo);
  fresh.bone_descriptor = std::move(bone_descriptor);
  *this = std::move(fresh);
}

void SkeletalAnimRuntime::SyncModel() {
  if (!model_handle.IsValid()) {
    return;
  }
  // The version is read first: a reload landing in between then shows as a
  // newer version on the next call.
  AssetManager& assets = Engine::asset_manager();
  uint32_t version = assets.GetVersion(model_handle);
  SyncModel(assets.GetOrStartLoad<Model>(model_handle).get(), version);
}

void SkeletalAnimRuntime::SyncModel(const Model* model, uint32_t version) {
  // TOCHECK: a model loaded again under a rig is unrun, it takes
  // reimporting one in the editor.
  if (initialized && version != model_version) {
    SetModel(model_handle);
  }
  if (initialized || !model) {
    return;
  }
  BuildRestPose(*model);
  model_version = version;

  // The pose is all a headless run needs: scripts read bones from it. The
  // buffer the skinned meshes draw with exists only with a renderer.
  if (auto renderer = Engine::renderer()) {
    if (!bone_ubo) {
      bone_ubo = renderer->CreateUniformBuffer("SkeletalAnimRuntime::bone_ubo",
                                               sizeof(BoneMatricesUniformData));
      bone_descriptor = renderer->CreateBoneDescriptors(bone_ubo);
    }
    UploadBones();
  }

  initialized = true;
}

void SkeletalAnimRuntime::BuildRestPose(const Model& model) {
  rest = RestPose(model.node_hierarchy);
  animated = rest;
  reference = ReferencePose(model.node_hierarchy);
  bound = BindPose(model);
  cloth = {};
  ToModelSpace(model.node_hierarchy, rest, node_transforms);
  SkinPose(model, node_transforms, bone_matrices);

  // A vertex stays as far from its bones as it is, however they move.
  bone_reach.assign(bone_matrices.size(), -1.0f);
  for (const auto& mesh : model.meshes) {
    for (const auto& v : mesh->vertices) {
      for (int w = 0; w < WIESEL_MAX_BONE_INFLUENCE; w++) {
        int bone = v.bone_indices[w];
        if (bone >= 0 && static_cast<size_t>(bone) < bone_reach.size() &&
            v.bone_weights[w] > 0.0f) {
          glm::vec3 inside(model.skeleton.bones[bone].inverse_bind_matrix *
                           glm::vec4(v.ppos, 1.0f));
          bone_reach[bone] = std::max(bone_reach[bone], glm::length(inside));
        }
      }
    }
  }
  FinishPose(model, nullptr, glm::mat4(1.0f));
}

void SkeletalAnimRuntime::FinishPose(const Model& model,
                                     const AnimationPlayer* player,
                                     const glm::mat4& world,
                                     float delta_time) {
  PROFILE_ZONE_SCOPED_N("SkeletalAnimRuntime::FinishPose");
  const NodeHierarchy& hierarchy = model.node_hierarchy;
  LocalPose pose = animated;
  for (const BonePoseOverride& turned : bone_overrides) {
    if (turned.node >= 0 && static_cast<size_t>(turned.node) < pose.size()) {
      glm::quat extra = glm::slerp(glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
                                   glm::normalize(turned.rotation),
                                   glm::clamp(turned.weight, 0.0f, 1.0f));
      pose[turned.node].rotation = pose[turned.node].rotation * extra;
    }
  }

  std::vector<ReachTarget> targets = reach_targets;
  if (!targets.empty()) {
    glm::mat4 to_model = glm::inverse(world);
    glm::quat turn = glm::conjugate(NodeTransform::FromMatrix(world).rotation);
    for (ReachTarget& target : targets) {
      target.position = glm::vec3(to_model * glm::vec4(target.position, 1.0f));
      if (target.rotation) {
        target.rotation = glm::normalize(turn * *target.rotation);
      }
    }
  }
  auto number = [player](const std::string& name, float fallback) {
    return player ? player->Number(name, fallback) : fallback;
  };
  ApplyConstraints(hierarchy, reference, player ? player->controller() : nullptr,
                   number, targets, pose);
  cloth.Update(hierarchy, bound, player ? player->controller() : nullptr,
               number, world, delta_time, pose);

  ToModelSpace(hierarchy, pose, node_transforms);
  SkinPose(model, node_transforms, bone_matrices);
  pose_bounds = {};
  for (size_t i = 0; i < pose.size(); i++) {
    int32_t bone = hierarchy.nodes[i].bone_index;
    if (bone >= 0 && static_cast<size_t>(bone) < bone_reach.size() &&
        bone_reach[bone] >= 0.0f) {
      const glm::mat4& node = node_transforms[i];
      glm::vec3 at(node[3]);
      float size =
          std::max({glm::length(glm::vec3(node[0])),
                    glm::length(glm::vec3(node[1])),
                    glm::length(glm::vec3(node[2]))});
      pose_bounds.Expand(at - size * bone_reach[bone]);
      pose_bounds.Expand(at + size * bone_reach[bone]);
    }
  }
  pose_dirty = false;
  UploadBones();
}

void SkeletalAnimRuntime::UploadBones() {
  if (!bone_ubo || !bone_ubo->data_) {
    return;
  }
  BoneMatricesUniformData gpu_data{};
  size_t count =
      std::min(bone_matrices.size(), static_cast<size_t>(WIESEL_MAX_BONES));
  for (size_t b = 0; b < count; b++) {
    gpu_data.bone_matrices[b] = bone_matrices[b];
  }
  memcpy(bone_ubo->data_, &gpu_data, sizeof(BoneMatricesUniformData));
}

}  // namespace wiesel