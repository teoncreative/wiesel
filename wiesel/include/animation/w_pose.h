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

struct AnimClipAssetData;
struct Model;

// One transform per node of a model, each inside its parent.
using LocalPose = std::vector<NodeTransform>;

NodeTransform Mix(const NodeTransform& a, const NodeTransform& b, float t);
// What a child at `local` has in the space `parent` is given in. Scale goes
// along each axis on its own, so no shear comes out.
NodeTransform Compose(const NodeTransform& parent, const NodeTransform& local);

// The nodes as the file has them.
LocalPose RestPose(const NodeHierarchy& hierarchy);
// The neutral stance of a model, usually with the arms held out. Motions are
// carried from model to model by how far they turn bones from it.
LocalPose ReferencePose(const NodeHierarchy& hierarchy);
// The stance the mesh was bound in.
LocalPose BindPose(const Model& model);
// Takes the stance the mesh was bound in as the neutral one. For files with
// motions, whose nodes are left in some frame of one of them.
void UseBindPoseAsReference(Model& model);
// Every node in the space of the model.
void ToModelSpace(const NodeHierarchy& hierarchy, const LocalPose& pose,
                  std::vector<glm::mat4>& nodes);
// The matrices that carry vertices along with their bones.
void SkinPose(const Model& model, const std::vector<glm::mat4>& nodes,
              std::vector<glm::mat4>& bones);

// Lays `over` over `pose`, each node as far as its weight says.
void BlendPose(LocalPose& pose, const LocalPose& over,
               std::span<const float> weights);
// The same, but a node turns the way `over` has it in the space of the
// model, no matter how the nodes above it are turned in `pose`. Aiming arms
// stay on target over hips that sway.
void BlendPoseInModelSpace(const NodeHierarchy& hierarchy, LocalPose& pose,
                           const LocalPose& over,
                           std::span<const float> weights);
// How far `moved` is from `from`, node by node.
LocalPose PoseDifference(const LocalPose& from, const LocalPose& moved);
void AddPose(LocalPose& pose, const LocalPose& difference,
             std::span<const float> weights);

// A pose together with the place of every node in the model. Moving a node
// carries everything below it along.
class ModelPose {
 public:
  ModelPose(const NodeHierarchy& hierarchy, LocalPose& pose);

  const NodeTransform& At(int32_t node) const { return nodes_[node]; }

  // The same node inside its parent.
  const NodeTransform& Local(int32_t node) const { return pose_[node]; }

  int32_t Parent(int32_t node) const;

  size_t size() const { return nodes_.size(); }

  // Around the joint of the node, by a turn given in the space of the model.
  void Turn(int32_t node, const glm::quat& turn);
  void SetRotation(int32_t node, const glm::quat& rotation);
  void SetLocalRotation(int32_t node, const glm::quat& rotation);

 private:
  void Update(int32_t first);

  const NodeHierarchy& hierarchy_;
  LocalPose& pose_;
  std::vector<NodeTransform> nodes_;
  std::vector<bool> moved_;
};

// --- Clips ---

// Which node of a model each channel of a clip moves, and how a motion made
// for another model is carried over: every bone turns as far from the neutral
// stance as it did there, bones keep their own length, and the way the hips
// travel is scaled by how high they are. The models may face different ways.
struct ClipBinding {
  struct Track {
    int32_t channel = -1;
    int32_t node = -1;
    // The motion was made for a model that stands differently.
    bool transfer = false;
    glm::quat before = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    glm::quat after = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    float reach = 1.0f;
    NodeTransform rest;  // in the neutral stance of this model
  };

  std::shared_ptr<const AnimClipAssetData> clip;
  std::vector<Track> tracks;
};

// Finds nodes by name. Where a name is not found as it is, namespaces, case
// and separators are ignored, so "mixamorig:LeftArm" moves "left_arm".
ClipBinding BindClip(std::shared_ptr<const AnimClipAssetData> clip,
                     const NodeHierarchy& hierarchy);
// Writes the nodes the clip moves and leaves the others. Time is in ticks.
void SampleClip(const ClipBinding& binding, float time, LocalPose& pose);
// Notes in every channel how its node stands in the model it came with. A
// bone without one that is not in the neutral stance gets a channel, since
// that is part of the motion too.
void RememberRest(std::vector<AnimationChannel>& channels,
                  const NodeHierarchy& hierarchy);

// --- Transitions ---

// Takes a rig from one motion to another. Only the new motion is played, and
// the distance to where the rig was fades out, starting at the speed it had.
// So a transition may be cut short by the next one at any time.
class PoseTransition {
 public:
  // `was` and `before` are the last two poses shown, `dt` apart.
  void Start(const LocalPose& was, const LocalPose& before, float dt,
             const LocalPose& to, float duration);
  void Apply(LocalPose& pose, float dt);

  void Stop() { offsets_.clear(); }

  bool IsActive() const { return !offsets_.empty(); }

  // How much of the transition is done, from 0 to 1.
  float Progress() const;

 private:
  // A distance that shrinks to nothing along a smooth curve.
  struct Fade {
    float a = 0.0f;
    float b = 0.0f;
    float c = 0.0f;
    float acceleration = 0.0f;
    float speed = 0.0f;
    float distance = 0.0f;
    float duration = 0.0f;

    Fade() = default;
    Fade(float distance, float speed, float duration);
    float At(float time) const;
  };

  struct Offset {
    glm::vec3 way = glm::vec3(0.0f);
    glm::vec3 axis = glm::vec3(0.0f, 1.0f, 0.0f);
    glm::vec3 scale = glm::vec3(0.0f);
    Fade position;
    Fade rotation;
    Fade size;
  };

  std::vector<Offset> offsets_;
  float elapsed_ = 0.0f;
  float duration_ = 0.0f;
};

}  // namespace wiesel
