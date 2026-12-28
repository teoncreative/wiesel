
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

#include <urkern/uuid.h>
#include <entt/entt.hpp>
#include "animation/w_animation_clip_asset.h"
#include "animation/w_animation_player.h"
#include "animation/w_cloth.h"
#include "core/w_reflect.h"
#include "events/w_events.h"
#include "math/w_aabb.h"
#include "math/w_math.h"
#include "rendering/w_buffer.h"
#include "rendering/w_descriptor.h"
#include "rendering/w_texture.h"
#include "ui/w_canvas.h"
#include "util/w_utils.h"
#include "w_pch.h"

namespace wiesel {
struct EventHandlerComponent {
  virtual void OnEvent(Event&);
};

struct IComponent {
  virtual ~IComponent() = default;
};

// Marker component for editor selection outline rendering.
// Added/removed by the editor when entity selection changes.
struct EditorSelectedComponent {
  glm::vec4 color = {0.369f, 0.467f, 0.608f, 1.0f};
  float thickness = 10.0f;
};

struct IdComponent : public IComponent {
  IdComponent(urkern::UUID id) : Id(id) {}

  IdComponent() = default;
  IdComponent(const IdComponent&) = default;

  urkern::UUID Id;
};

struct TreeComponent : public IComponent {
  TreeComponent() = default;
  TreeComponent(const TreeComponent&) = default;

  entt::entity parent = entt::null;
  std::vector<entt::entity> children;
};

WCLASS()

struct TagComponent : public IComponent {
  TagComponent(const std::string& name) : name(name) {}

  TagComponent() = default;
  TagComponent(const TagComponent&) = default;

  WPROPERTY(Serializable)
  std::string name;  // entity name
  WPROPERTY(Serializable)
  std::vector<std::string> tags;  // game tags ("Enemy", "Player", etc.)

  bool HasTag(const std::string& tag) const {
    return std::find(tags.begin(), tags.end(), tag) != tags.end();
  }

  void AddTag(const std::string& tag) {
    if (!HasTag(tag)) {
      tags.push_back(tag);
    }
  }

  void RemoveTag(const std::string& tag) {
    tags.erase(std::ranges::remove(tags, tag).begin(), tags.end());
  }
};

struct TransformComponent : public IComponent {
  TransformComponent() = default;
  TransformComponent(const TransformComponent&) = default;

  // Direction vectors (from cached transform matrix)
  glm::vec3 GetForward();
  glm::vec3 GetBackward();
  glm::vec3 GetLeft();
  glm::vec3 GetRight();
  glm::vec3 GetUp();
  glm::vec3 GetDown();

  // Getters (read-only, no dirty flag)
  const glm::vec3& GetPosition() const { return position_; }

  const glm::vec3& GetRotation() const { return rotation_; }

  const glm::vec3& GetScale() const { return scale_; }

  const glm::vec3& GetPivot() const { return pivot_; }

  bool IsChanged() const { return is_changed_; }

  const glm::mat4& GetTransformMatrix() const { return transform_matrix_; }

  const glm::mat3& GetNormalMatrix() const { return normal_matrix_; }

  // Setters (mark dirty automatically)
  void SetPosition(const glm::vec3& pos) {
    position_ = pos;
    is_changed_ = true;
  }

  void SetPosition(float x, float y, float z) {
    position_ = {x, y, z};
    is_changed_ = true;
  }

  void SetRotation(const glm::vec3& rot) {
    rotation_ = rot;
    is_changed_ = true;
  }

  void SetRotation(float x, float y, float z) {
    rotation_ = {x, y, z};
    is_changed_ = true;
  }

  void SetScale(const glm::vec3& scale) {
    scale_ = scale;
    is_changed_ = true;
  }

  void SetScale(float x, float y, float z) {
    scale_ = {x, y, z};
    is_changed_ = true;
  }

  void SetPivot(const glm::vec3& pivot) {
    pivot_ = pivot;
    is_changed_ = true;
  }

  // World-space getters (from cached transform matrix)
  glm::vec3 GetWorldPosition() const { return glm::vec3(transform_matrix_[3]); }

  glm::vec3 GetWorldScale() const {
    return {glm::length(glm::vec3(transform_matrix_[0])),
            glm::length(glm::vec3(transform_matrix_[1])),
            glm::length(glm::vec3(transform_matrix_[2]))};
  }

  // Direction conversion between local and world space
  glm::vec3 LocalToWorldDirection(const glm::vec3& dir) const {
    return glm::normalize(glm::mat3(transform_matrix_) * dir);
  }

  glm::vec3 WorldToLocalDirection(const glm::vec3& dir) const {
    return glm::normalize(glm::inverse(glm::mat3(transform_matrix_)) * dir);
  }

  // Point conversion between local and world space
  glm::vec3 LocalToWorldPoint(const glm::vec3& point) const {
    return glm::vec3(transform_matrix_ * glm::vec4(point, 1.0f));
  }

  glm::vec3 WorldToLocalPoint(const glm::vec3& point) const {
    return glm::vec3(glm::inverse(transform_matrix_) * glm::vec4(point, 1.0f));
  }

  enum class Space { Local, World };

  // Relative modifiers
  void Move(const glm::vec3& delta) {
    position_ += delta;
    is_changed_ = true;
  }

  void Move(float dx, float dy, float dz) { Move({dx, dy, dz}); }

  // Translate with space selection
  void Translate(const glm::vec3& delta, Space space = Space::Local) {
    if (space == Space::Local) {
      glm::mat3 rot = glm::mat3(transform_matrix_);
      // Strip scale by normalizing each column
      rot[0] = glm::normalize(rot[0]);  // local Right
      rot[1] = glm::normalize(rot[1]);  // local Up
      rot[2] = glm::normalize(rot[2]);  // local Forward
      position_ += rot * delta;
    } else {
      position_ += delta;
    }
    is_changed_ = true;
  }

  // Turns around an axis: one of the object's own in local space, one of
  // its parent's in world space, which is the world for an entity without a
  // parent.
  void Rotate(const glm::vec3& axis, float degrees, Space space = Space::Local);

  void Rotate(const glm::vec3& delta) {
    rotation_ += delta;
    is_changed_ = true;
  }

  void Rotate(float dx, float dy, float dz) { Rotate({dx, dy, dz}); }

  void Resize(const glm::vec3& delta) {
    scale_ += delta;
    is_changed_ = true;
  }

  void Resize(float dx, float dy, float dz) { Resize({dx, dy, dz}); }

  // The transform relative to the parent, from the values as they are now.
  glm::mat4 GetLocalMatrix() const;

  // Sets position, rotation and scale so the local matrix becomes `local`.
  // The pivot stays. Rotation and scale are left exactly as they are when
  // only the place changes, so a move does not rewrite 270 degrees as -90.
  void SetLocalMatrix(const glm::mat4& local);

  // Internal: used by scene to update cached matrices and reset flag
  void SetTransformMatrix(const glm::mat4& mat) {
    transform_matrix_ = mat;
    normal_matrix_ = math::NormalMatrix(mat);
  }

  void ClearChanged() { is_changed_ = false; }

  void MarkChanged() { is_changed_ = true; }

  // Direct mutable access (for serialization, physics sync, editor inspector)
  glm::vec3& PositionMut() { return position_; }

  glm::vec3& RotationMut() { return rotation_; }

  glm::vec3& ScaleMut() { return scale_; }

  glm::vec3& PivotMut() { return pivot_; }

 private:
  glm::vec3 position_ = {0.0f, 0.0f, 0.0f};
  glm::vec3 rotation_ = {0.0f, 0.0f, 0.0f};  // in degrees
  glm::vec3 scale_ = {1.0f, 1.0f, 1.0f};
  glm::vec3 pivot_ = {0.0f, 0.0f, 0.0f};
  bool is_changed_ = true;
  glm::mat4 transform_matrix_ = glm::mat4(1.0f);
  glm::mat3 normal_matrix_ = glm::mat3(1.0f);
};

struct RectangleTransformComponent : public IComponent {
  glm::vec2 position = {0.0f, 0.0f};
  float rotation = 0.0f;
  glm::vec2 size = {100.0f, 100.0f};
  glm::vec2 scale = {1.0f, 1.0f};
  AnchorPreset anchor = AnchorPreset::TopLeft;  // point on parent
  AnchorPreset pivot = AnchorPreset::TopLeft;   // point on self
  SizeMode size_mode_x = SizeMode::Fixed;
  SizeMode size_mode_y = SizeMode::Fixed;
  glm::vec4 padding = {0.0f, 0.0f, 0.0f,
                       0.0f};  // inner padding (left, top, right, bottom)
  glm::vec4 margin = {0.0f, 0.0f, 0.0f,
                      0.0f};  // outer margin (left, top, right, bottom)

  // Computed by layout system (screen-space pixels)
  glm::vec2 computed_position = {0.0f, 0.0f};
  glm::vec2 computed_size = {0.0f, 0.0f};
  int32_t draw_order = 0;  // tree-traversal order for correct z-ordering

  void MarkChanged() { /* no op for now */ }
};

// Unified animation component - drives both skeletal and sprite animation
// via a shared controller asset (.wanimcontroller). The animation system
// auto-emplaces SkeletalAnimRuntime or SpriteAnimRuntime based on what
// other components the entity has.
WCLASS()

struct AnimatorComponent : public IComponent {
  AnimatorComponent() = default;

  WPROPERTY(Serializable)
  AssetHandle controller_handle;  // -> .wanimcontroller

  AnimationPlayer player;  // runtime state (not serialized)

  WPROPERTY(Serializable)
  float playback_speed = 1.0f;
  WPROPERTY(Serializable)
  bool playing = true;
};

// Keeps an entity on a bone, or on any other node, of the rig above it: a
// weapon in a hand, a hat on a head. The entity takes over place and turn of
// the node, so an offset belongs on a child of it.
WCLASS()

struct BoneAttachmentComponent : public IComponent {
  BoneAttachmentComponent() = default;

  WPROPERTY(Serializable)
  std::string bone;
};

// A rotation laid over a bone on top of what the animation gave it, in the
// bone's own space. `node` indexes the model's node hierarchy.
struct BonePoseOverride {
  int32_t node = -1;
  glm::quat rotation = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
  // 0 leaves the bone as animated, 1 applies the whole rotation.
  float weight = 1.0f;
};

// Transient runtime data for skeletal animation, on the entity skinned
// meshes name as their skeleton root. SkinnedMeshSystem creates it and keeps
// it on the model those meshes draw.
struct SkeletalAnimRuntime {
  // Computed each frame
  std::vector<glm::mat4> bone_matrices;
  std::vector<glm::mat4> node_transforms;

  // The model with nothing moved, and the pose the animation made, before
  // anything below is laid over it.
  LocalPose rest;
  LocalPose animated;
  // The neutral stance of the model, which constraints measure from.
  LocalPose reference;
  // The stance the mesh was made in, which is how cloth lies on the body.
  LocalPose bound;

  // Rotations scripts lay over bones, applied after the animation and
  // before the constraints. One per bone.
  std::vector<BonePoseOverride> bone_overrides;
  // Where scripts want bones to be, in world space. One per constraint.
  std::vector<ReachTarget> reach_targets;
  // The skirts, capes and hair of the rig.
  ClothSimulation cloth;
  // Set when the rig has to be posed again.
  bool pose_dirty = false;

  // Lays `rotation` over the bone at a node of the model, or replaces what
  // was set for it.
  void SetBoneOverride(int32_t node, const glm::quat& rotation, float weight);
  void ClearBoneOverride(int32_t node);
  void ClearBoneOverrides();

  void SetReachTarget(const ReachTarget& target);
  // An empty name clears them all.
  void ClearReachTarget(const std::string& name);

  // GPU resources for bone matrices (shared by all skinned meshes referencing
  // this entity as skeleton_root). Created once and kept across models.
  std::shared_ptr<UniformBuffer> bone_ubo;
  std::shared_ptr<DescriptorSet> bone_descriptor;

  // Holds the mesh as it is posed. Used for frustum culling and debug bounds
  // visualization.
  AABB pose_bounds;
  // How far from each bone the vertices are that it moves, before the size
  // of the bone.
  std::vector<float> bone_reach;

  // The model the rig plays, and the asset version its pose was built from.
  AssetHandle model_handle;
  uint32_t model_version = 0;

  // Whether the rest pose of the model has been built.
  bool initialized = false;

  // Puts the rig on a model. Nothing that addressed the old model's nodes
  // is kept: pose, crossfade and the bone rotations scripts set.
  void SetModel(AssetHandle model);

  // Brings the rig up to its model as the asset manager has it: builds the
  // rest pose once the model has loaded, and starts over when it was loaded
  // again, which makes it another model.
  void SyncModel();
  // The same for a model at hand, null while it is not loaded.
  void SyncModel(const Model* model, uint32_t version);

  void BuildRestPose(const Model& model);

  // Makes the final pose out of the animated one: the rotations of scripts,
  // then the constraints of `player`, null for none. `world` places the rig.
  // Cloth moves on by `delta_time`.
  void FinishPose(const Model& model, const AnimationPlayer* player,
                  const glm::mat4& world, float delta_time = 0.0f);

  // Copies the bone matrices into the buffer the skinned meshes draw with.
  void UploadBones();
};

// Transient runtime data for sprite animation. Emplaced automatically
// by AnimationSystem when the entity has AnimatorComponent + SpriteRendererComponent.
struct SpriteAnimRuntime {
  uint32_t current_frame_index = 0;
  float frame_timer = 0.0f;
  std::shared_ptr<AnimClipAssetData> current_clip;
};

}  // namespace wiesel