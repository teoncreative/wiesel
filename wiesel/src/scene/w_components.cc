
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
#include "animation/w_animator.h"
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

// --- AnimatorComponent ---

void AnimatorComponent::SetBool(const std::string& name, bool value) {
  state_machine.SetBool(name, value);
}

void AnimatorComponent::SetInt(const std::string& name, int value) {
  state_machine.SetInt(name, value);
}

void AnimatorComponent::SetFloat(const std::string& name, float value) {
  state_machine.SetFloat(name, value);
}

void AnimatorComponent::SetTrigger(const std::string& name) {
  state_machine.SetTrigger(name);
}

bool AnimatorComponent::GetBool(const std::string& name) const {
  return state_machine.GetBool(name);
}

int AnimatorComponent::GetInt(const std::string& name) const {
  return state_machine.GetInt(name);
}

float AnimatorComponent::GetFloat(const std::string& name) const {
  return state_machine.GetFloat(name);
}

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

void AnimatorComponent::Play(const std::string& state_name) {
  state_machine.current_state = state_name;
  state_machine.state_time = 0.0f;
}

void AnimatorComponent::Stop() {
  playing = false;
}

std::string AnimatorComponent::GetCurrentState() const {
  return state_machine.current_state;
}

// --- SkeletalAnimRuntime ---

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
  AnimationClip rest_clip;
  Animator::Evaluate(model, rest_clip, 0.0f, bone_matrices, node_transforms);

  rest_pose_bounds = {};
  for (const auto& mesh : model.meshes) {
    for (const auto& v : mesh->vertices) {
      glm::vec4 skinned_pos(0.0f);
      for (int w = 0; w < WIESEL_MAX_BONE_INFLUENCE; w++) {
        int bone_id = v.bone_indices[w];
        float weight = v.bone_weights[w];
        if (bone_id >= 0 && bone_id < static_cast<int>(bone_matrices.size()) &&
            weight > 0.0f) {
          skinned_pos +=
              bone_matrices[bone_id] * glm::vec4(v.ppos, 1.0f) * weight;
        }
      }
      rest_pose_bounds.Expand(glm::vec3(skinned_pos));
    }
  }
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