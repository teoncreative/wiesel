//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "animation/w_pose.h"

#include "animation/w_animation_clip_asset.h"
#include "rendering/w_mesh.h"

namespace wiesel {

namespace {

const glm::quat kStraight = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);

bool HasParent(const NodeHierarchy& hierarchy, size_t node) {
  int32_t parent = hierarchy.nodes[node].parent_index;
  return parent >= 0 && static_cast<size_t>(parent) < node;
}

// The value of a channel at a time, or of its first or last key outside.
template <typename T>
T Sample(const std::vector<AnimationKey<T>>& keys, float time) {
  auto next = std::upper_bound(
      keys.begin(), keys.end(), time,
      [](float t, const AnimationKey<T>& key) { return t < key.time; });
  if (next == keys.begin()) {
    return keys.front().value;
  }
  if (next == keys.end()) {
    return keys.back().value;
  }
  auto last = next - 1;
  float t = (time - last->time) / (next->time - last->time);
  if constexpr (std::is_same_v<T, glm::quat>) {
    return glm::slerp(last->value, next->value, t);
  } else {
    return glm::mix(last->value, next->value, t);
  }
}

// How many times as large, 1 along an axis that had no size.
glm::vec3 Ratio(const glm::vec3& size, const glm::vec3& before) {
  glm::vec3 out(1.0f);
  for (int i = 0; i < 3; i++) {
    if (std::abs(before[i]) > 1e-12f) {
      out[i] = size[i] / before[i];
    }
  }
  return out;
}

bool Same(const glm::quat& a, const glm::quat& b) {
  return std::abs(glm::dot(a, b)) > 0.999999f;
}

std::vector<NodeTransform> ModelTransforms(const NodeHierarchy& hierarchy,
                                           const LocalPose& pose) {
  std::vector<NodeTransform> nodes(pose.size());
  for (size_t i = 0; i < pose.size(); i++) {
    nodes[i] = HasParent(hierarchy, i)
                   ? Compose(nodes[hierarchy.nodes[i].parent_index], pose[i])
                   : pose[i];
  }
  return nodes;
}

// How two models differ as a whole, seen from the one a motion was made for.
struct ModelDifference {
  // Around the up axis, from the way that one faces to the way this one does.
  glm::quat facing = kStraight;
  // How much higher the hips are.
  float reach = 1.0f;
};

ModelDifference Compare(const std::vector<ClipBinding::Track>& tracks,
                        const AnimClipAssetData& clip,
                        const std::vector<NodeTransform>& nodes) {
  struct Pair {
    int32_t node;
    glm::vec3 here;
    glm::vec3 there;
  };

  std::vector<Pair> pairs;
  for (const ClipBinding::Track& track : tracks) {
    if (const auto& rest = clip.bone_channels[track.channel].rest) {
      pairs.push_back({track.node, nodes[track.node].position, rest->place});
    }
  }
  ModelDifference out;
  if (pairs.empty()) {
    return out;
  }
  glm::vec3 middle(0.0f);
  glm::vec3 middle_there(0.0f);
  float lowest = std::numeric_limits<float>::max();
  float lowest_there = std::numeric_limits<float>::max();
  for (const Pair& pair : pairs) {
    middle += pair.here / static_cast<float>(pairs.size());
    middle_there += pair.there / static_cast<float>(pairs.size());
    lowest = std::min(lowest, pair.here.y);
    lowest_there = std::min(lowest_there, pair.there.y);
  }

  // The turn that brings the joints of both closest to each other.
  float along = 0.0f;
  float across = 0.0f;
  float size = 0.0f;
  float size_there = 0.0f;
  for (const Pair& pair : pairs) {
    glm::vec3 a = pair.there - middle_there;
    glm::vec3 b = pair.here - middle;
    along += a.x * b.x + a.z * b.z;
    across += a.z * b.x - a.x * b.z;
    size += b.x * b.x + b.z * b.z;
    size_there += a.x * a.x + a.z * a.z;
  }
  // A handful of joints above each other say nothing about a direction.
  // Programs disagree in quarter turns, the rest is from the proportions.
  float sure = std::sqrt(along * along + across * across);
  if (sure > 0.5f * std::sqrt(size * size_there) && sure > 1e-6f) {
    const float quarter = glm::half_pi<float>();
    float angle = std::atan2(across, along);
    float straight = std::round(angle / quarter) * quarter;
    if (std::abs(angle - straight) < glm::radians(15.0f)) {
      angle = straight;
    }
    out.facing = glm::angleAxis(angle, glm::vec3(0.0f, 1.0f, 0.0f));
  }

  // The hips are the topmost moved node that stands above the feet.
  const Pair* hips = nullptr;
  for (const Pair& pair : pairs) {
    if (pair.here.y - lowest > 1e-3f && pair.there.y - lowest_there > 1e-3f &&
        (!hips || pair.node < hips->node)) {
      hips = &pair;
    }
  }
  if (hips) {
    out.reach = (hips->here.y - lowest) / (hips->there.y - lowest_there);
  }
  return out;
}

}  // namespace

std::string PlainNodeName(const std::string& name) {
  size_t start = name.find_last_of(":|");
  std::string plain;
  for (size_t i = start == std::string::npos ? 0 : start + 1; i < name.size();
       i++) {
    unsigned char c = static_cast<unsigned char>(name[i]);
    if (std::isalnum(c)) {
      plain += static_cast<char>(std::tolower(c));
    }
  }
  constexpr std::string_view kPrefix = "mixamorig";
  if (plain.starts_with(kPrefix) && plain.size() > kPrefix.size()) {
    plain.erase(0, kPrefix.size());
  }
  return plain;
}

void NodeHierarchy::IndexPlainNames() {
  plain_name_to_index.clear();
  for (size_t i = 0; i < nodes.size(); i++) {
    auto [it, added] = plain_name_to_index.emplace(PlainNodeName(nodes[i].name),
                                                   static_cast<int32_t>(i));
    if (!added) {
      it->second = -1;
    }
  }
}

int32_t NodeHierarchy::FindNode(const std::string& name) const {
  auto it = node_name_to_index.find(name);
  if (it != node_name_to_index.end()) {
    return it->second;
  }
  auto plain = plain_name_to_index.find(PlainNodeName(name));
  return plain != plain_name_to_index.end() ? plain->second : -1;
}

// By hand, since glm::decompose gives up on sizes below half a percent and on
// nodes that are scaled to nothing to hide them.
NodeTransform NodeTransform::FromMatrix(const glm::mat4& matrix) {
  NodeTransform out;
  out.position = glm::vec3(matrix[3]);
  glm::mat3 axes(matrix);
  float mirrored = glm::determinant(axes) < 0.0f ? -1.0f : 1.0f;
  int32_t flat = 0;
  for (int i = 0; i < 3; i++) {
    float length = glm::length(axes[i]);
    out.scale[i] = mirrored * length;
    if (length > 1e-12f) {
      axes[i] *= mirrored / length;
    } else {
      axes[i] = glm::vec3(0.0f);
      flat++;
    }
  }
  if (flat > 1) {
    // One axis or none is left, any turn that keeps it will do.
    int kept = axes[0] != glm::vec3(0.0f)   ? 0
               : axes[1] != glm::vec3(0.0f) ? 1
                                            : 2;
    if (flat == 2) {
      glm::vec3 unit(0.0f);
      unit[kept] = 1.0f;
      out.rotation = glm::normalize(glm::rotation(unit, axes[kept]));
    }
    return out;
  }
  for (int i = 0; i < 3; i++) {
    if (axes[i] == glm::vec3(0.0f)) {
      axes[i] =
          glm::normalize(glm::cross(axes[(i + 1) % 3], axes[(i + 2) % 3]));
    }
  }
  out.rotation = glm::normalize(glm::quat_cast(axes));
  return out;
}

glm::mat4 NodeTransform::ToMatrix() const {
  glm::mat4 matrix = glm::mat4_cast(rotation);
  matrix[0] *= scale.x;
  matrix[1] *= scale.y;
  matrix[2] *= scale.z;
  matrix[3] = glm::vec4(position, 1.0f);
  return matrix;
}

NodeTransform Mix(const NodeTransform& a, const NodeTransform& b, float t) {
  return {glm::mix(a.position, b.position, t),
          glm::slerp(a.rotation, b.rotation, t), glm::mix(a.scale, b.scale, t)};
}

NodeTransform Compose(const NodeTransform& parent, const NodeTransform& local) {
  return {parent.position + parent.rotation * (parent.scale * local.position),
          glm::normalize(parent.rotation * local.rotation),
          parent.scale * local.scale};
}

LocalPose RestPose(const NodeHierarchy& hierarchy) {
  LocalPose pose;
  pose.reserve(hierarchy.nodes.size());
  for (const NodeInfo& node : hierarchy.nodes) {
    pose.push_back(NodeTransform::FromMatrix(node.local_transform));
  }
  return pose;
}

LocalPose ReferencePose(const NodeHierarchy& hierarchy) {
  LocalPose pose = RestPose(hierarchy);
  for (size_t i = 0; i < pose.size(); i++) {
    if (hierarchy.nodes[i].reference) {
      pose[i] = *hierarchy.nodes[i].reference;
    }
  }
  return pose;
}

LocalPose BindPose(const Model& model) {
  const NodeHierarchy& hierarchy = model.node_hierarchy;
  LocalPose pose = RestPose(hierarchy);
  // Where the mesh was when it was bound.
  glm::mat4 mesh(1.0f);
  for (const std::shared_ptr<Mesh>& item : model.meshes) {
    if (item->node_index >= 0) {
      mesh = hierarchy.GetWorldTransform(item->node_index);
      break;
    }
  }
  std::vector<glm::mat4> nodes(hierarchy.nodes.size());
  for (size_t i = 0; i < nodes.size(); i++) {
    const NodeInfo& node = hierarchy.nodes[i];
    glm::mat4 parent =
        HasParent(hierarchy, i) ? nodes[node.parent_index] : glm::mat4(1.0f);
    int32_t bone = node.bone_index;
    if (bone < 0 || static_cast<size_t>(bone) >= model.skeleton.bones.size()) {
      nodes[i] = parent * node.local_transform;
      continue;
    }
    nodes[i] =
        mesh * glm::inverse(model.skeleton.bones[bone].inverse_bind_matrix);
    pose[i] = NodeTransform::FromMatrix(glm::inverse(parent) * nodes[i]);
  }
  return pose;
}

void UseBindPoseAsReference(Model& model) {
  LocalPose pose = BindPose(model);
  std::vector<NodeInfo>& nodes = model.node_hierarchy.nodes;
  for (size_t i = 0; i < nodes.size(); i++) {
    int32_t bone = nodes[i].bone_index;
    if (bone >= 0 &&
        static_cast<size_t>(bone) < model.skeleton.bones.size()) {
      nodes[i].reference = pose[i];
    }
  }
}

void ToModelSpace(const NodeHierarchy& hierarchy, const LocalPose& pose,
                  std::vector<glm::mat4>& nodes) {
  nodes.resize(pose.size());
  for (size_t i = 0; i < pose.size(); i++) {
    glm::mat4 local = pose[i].ToMatrix();
    nodes[i] = HasParent(hierarchy, i)
                   ? nodes[hierarchy.nodes[i].parent_index] * local
                   : local;
  }
}

void SkinPose(const Model& model, const std::vector<glm::mat4>& nodes,
              std::vector<glm::mat4>& bones) {
  const std::vector<NodeInfo>& infos = model.node_hierarchy.nodes;
  bones.resize(model.skeleton.bones.size(), glm::mat4(1.0f));
  for (size_t i = 0; i < infos.size() && i < nodes.size(); i++) {
    int32_t bone = infos[i].bone_index;
    if (bone >= 0 && static_cast<size_t>(bone) < bones.size()) {
      bones[bone] = nodes[i] * model.skeleton.bones[bone].inverse_bind_matrix;
    }
  }
}

void BlendPose(LocalPose& pose, const LocalPose& over,
               std::span<const float> weights) {
  for (size_t i = 0; i < pose.size(); i++) {
    if (weights[i] > 0.0f) {
      pose[i] = Mix(pose[i], over[i], weights[i]);
    }
  }
}

void BlendPoseInModelSpace(const NodeHierarchy& hierarchy, LocalPose& pose,
                           const LocalPose& over,
                           std::span<const float> weights) {
  // How every node is turned in the model: before, laid over and after.
  std::vector<glm::quat> old(pose.size());
  std::vector<glm::quat> wanted(pose.size());
  std::vector<glm::quat> now(pose.size());
  for (size_t i = 0; i < pose.size(); i++) {
    int32_t parent =
        HasParent(hierarchy, i) ? hierarchy.nodes[i].parent_index : -1;
    auto under = [parent](const std::vector<glm::quat>& all) {
      return parent < 0 ? kStraight : all[parent];
    };
    old[i] = under(old) * pose[i].rotation;
    wanted[i] = under(wanted) * over[i].rotation;
    if (weights[i] > 0.0f) {
      pose[i] = Mix(pose[i], over[i], weights[i]);
      now[i] = glm::normalize(glm::slerp(old[i], wanted[i], weights[i]));
      pose[i].rotation = glm::normalize(glm::conjugate(under(now)) * now[i]);
    } else {
      now[i] = under(now) * pose[i].rotation;
    }
  }
}

LocalPose PoseDifference(const LocalPose& from, const LocalPose& moved) {
  LocalPose out(from.size());
  for (size_t i = 0; i < from.size(); i++) {
    out[i] = {moved[i].position - from[i].position,
              glm::conjugate(from[i].rotation) * moved[i].rotation,
              Ratio(moved[i].scale, from[i].scale)};
  }
  return out;
}

void AddPose(LocalPose& pose, const LocalPose& difference,
             std::span<const float> weights) {
  const NodeTransform none;
  for (size_t i = 0; i < pose.size(); i++) {
    if (weights[i] > 0.0f) {
      NodeTransform part = Mix(none, difference[i], weights[i]);
      pose[i].position += part.position;
      pose[i].rotation = glm::normalize(pose[i].rotation * part.rotation);
      pose[i].scale *= part.scale;
    }
  }
}

// --- ModelPose ---

ModelPose::ModelPose(const NodeHierarchy& hierarchy, LocalPose& pose)
    : hierarchy_(hierarchy),
      pose_(pose),
      nodes_(ModelTransforms(hierarchy, pose)) {}

int32_t ModelPose::Parent(int32_t node) const {
  return HasParent(hierarchy_, node) ? hierarchy_.nodes[node].parent_index : -1;
}

void ModelPose::Turn(int32_t node, const glm::quat& turn) {
  SetRotation(node, turn * nodes_[node].rotation);
}

void ModelPose::SetRotation(int32_t node, const glm::quat& rotation) {
  int32_t parent = Parent(node);
  SetLocalRotation(
      node, parent < 0 ? rotation
                       : glm::conjugate(nodes_[parent].rotation) * rotation);
}

void ModelPose::SetLocalRotation(int32_t node, const glm::quat& rotation) {
  pose_[node].rotation = glm::normalize(rotation);
  Update(node);
}

void ModelPose::Update(int32_t first) {
  moved_.assign(nodes_.size(), false);
  for (size_t i = first; i < nodes_.size(); i++) {
    int32_t parent = Parent(static_cast<int32_t>(i));
    if (i == static_cast<size_t>(first) || (parent >= 0 && moved_[parent])) {
      nodes_[i] = parent < 0 ? pose_[i] : Compose(nodes_[parent], pose_[i]);
      moved_[i] = true;
    }
  }
}

// --- Clips ---

ClipBinding BindClip(std::shared_ptr<const AnimClipAssetData> clip,
                     const NodeHierarchy& hierarchy) {
  ClipBinding binding;
  for (size_t c = 0; c < clip->bone_channels.size(); c++) {
    int32_t node = hierarchy.FindNode(clip->bone_channels[c].node_name);
    if (node >= 0) {
      ClipBinding::Track track;
      track.channel = static_cast<int32_t>(c);
      track.node = node;
      binding.tracks.push_back(track);
    }
  }

  LocalPose reference = ReferencePose(hierarchy);
  std::vector<NodeTransform> nodes = ModelTransforms(hierarchy, reference);
  ModelDifference difference = Compare(binding.tracks, *clip, nodes);
  for (ClipBinding::Track& track : binding.tracks) {
    const std::optional<ChannelRest>& there =
        clip->bone_channels[track.channel].rest;
    if (!there) {
      continue;
    }
    track.rest = reference[track.node];
    track.reach = difference.reach;
    glm::quat above =
        HasParent(hierarchy, track.node)
            ? nodes[hierarchy.nodes[track.node].parent_index].rotation
            : kStraight;
    glm::quat above_there = difference.facing * there->parent_rotation;
    track.before = glm::normalize(glm::conjugate(above) * above_there);
    track.after =
        glm::normalize(glm::conjugate(above_there * there->local.rotation) *
                       nodes[track.node].rotation);
    track.transfer =
        !Same(track.before, kStraight) || !Same(track.after, kStraight) ||
        glm::distance(there->local.position, track.rest.position) > 1e-4f ||
        glm::distance(there->local.scale, track.rest.scale) > 1e-4f;
  }
  binding.clip = std::move(clip);
  return binding;
}

void SampleClip(const ClipBinding& binding, float time, LocalPose& pose) {
  for (const ClipBinding::Track& track : binding.tracks) {
    const AnimationChannel& channel =
        binding.clip->bone_channels[track.channel];
    NodeTransform& node = pose[track.node];
    if (!channel.position_keys.empty()) {
      node.position = Sample(channel.position_keys, time);
      if (track.transfer) {
        node.position =
            track.rest.position +
            track.before *
                ((node.position - channel.rest->local.position) * track.reach);
      }
    }
    if (!channel.rotation_keys.empty()) {
      node.rotation = glm::normalize(Sample(channel.rotation_keys, time));
      if (track.transfer) {
        node.rotation =
            glm::normalize(track.before * node.rotation * track.after);
      }
    }
    if (!channel.scale_keys.empty()) {
      node.scale = Sample(channel.scale_keys, time);
      if (track.transfer) {
        node.scale *= Ratio(track.rest.scale, channel.rest->local.scale);
      }
    }
  }
}

void RememberRest(std::vector<AnimationChannel>& channels,
                  const NodeHierarchy& hierarchy) {
  LocalPose reference = ReferencePose(hierarchy);
  std::vector<NodeTransform> nodes = ModelTransforms(hierarchy, reference);
  std::vector<bool> moved(nodes.size(), false);
  for (const AnimationChannel& channel : channels) {
    int32_t node = hierarchy.FindNode(channel.node_name);
    if (node >= 0) {
      moved[node] = true;
    }
  }
  for (size_t i = 0; i < nodes.size(); i++) {
    const NodeInfo& info = hierarchy.nodes[i];
    if (moved[i] || info.bone_index < 0 || !info.reference) {
      continue;
    }
    NodeTransform held = NodeTransform::FromMatrix(info.local_transform);
    if (!Same(held.rotation, reference[i].rotation) ||
        glm::distance(held.position, reference[i].position) > 1e-4f) {
      AnimationChannel channel;
      channel.node_name = info.name;
      channel.position_keys = {{0.0f, held.position}};
      channel.rotation_keys = {{0.0f, held.rotation}};
      channel.scale_keys = {{0.0f, held.scale}};
      channels.push_back(std::move(channel));
    }
  }
  for (AnimationChannel& channel : channels) {
    int32_t node = hierarchy.FindNode(channel.node_name);
    if (node >= 0) {
      channel.rest = {reference[node],
                      HasParent(hierarchy, node)
                          ? nodes[hierarchy.nodes[node].parent_index].rotation
                          : kStraight,
                      nodes[node].position};
    }
  }
}

// --- PoseTransition ---

// A curve of fifth order that ends at rest, after David Bollo's
// "Inertialization" (GDC 2018).
PoseTransition::Fade::Fade(float distance, float speed, float duration)
    : distance(distance), duration(duration) {
  if (distance < 1e-6f || duration <= 0.0f) {
    this->distance = 0.0f;
    this->duration = 0.0f;
    return;
  }
  // Moving away from the target would overshoot, and a fast approach has to
  // end sooner.
  this->speed = std::min(speed, 0.0f);
  if (this->speed < 0.0f) {
    this->duration = std::min(duration, -5.0f * distance / this->speed);
  }
  float t = this->duration;
  float v = this->speed;
  float x = distance;
  acceleration = std::max(0.0f, (-8.0f * v * t - 20.0f * x) / (t * t));
  float bend = acceleration * t * t;
  a = -(bend + 6.0f * v * t + 12.0f * x) / (2.0f * t * t * t * t * t);
  b = (3.0f * bend + 16.0f * v * t + 30.0f * x) / (2.0f * t * t * t * t);
  c = -(3.0f * bend + 12.0f * v * t + 20.0f * x) / (2.0f * t * t * t);
}

float PoseTransition::Fade::At(float time) const {
  if (time >= duration) {
    return 0.0f;
  }
  float t = time;
  return ((((a * t + b) * t + c) * t + 0.5f * acceleration) * t + speed) * t +
         distance;
}

void PoseTransition::Start(const LocalPose& was, const LocalPose& before,
                           float dt, const LocalPose& to, float duration) {
  elapsed_ = 0.0f;
  duration_ = duration;
  offsets_.assign(to.size(), {});
  float rate = dt > 0.0f ? 1.0f / dt : 0.0f;
  // From one pose to another, the short way around.
  auto turned = [](const glm::quat& from, const glm::quat& target) {
    glm::quat turn = glm::conjugate(target) * from;
    return turn.w < 0.0f ? -turn : turn;
  };
  for (size_t i = 0; i < to.size(); i++) {
    Offset& offset = offsets_[i];
    glm::vec3 way = was[i].position - to[i].position;
    float distance = glm::length(way);
    if (distance > 1e-6f) {
      offset.way = way / distance;
      float earlier = glm::dot(before[i].position - to[i].position, offset.way);
      offset.position = Fade(distance, (distance - earlier) * rate, duration);
    }
    glm::quat turn = turned(was[i].rotation, to[i].rotation);
    glm::vec3 axis(turn.x, turn.y, turn.z);
    float sine = glm::length(axis);
    if (sine > 1e-6f) {
      offset.axis = axis / sine;
      float angle = 2.0f * std::atan2(sine, turn.w);
      glm::quat last = turned(before[i].rotation, to[i].rotation);
      float earlier =
          2.0f *
          std::atan2(glm::dot(glm::vec3(last.x, last.y, last.z), offset.axis),
                     last.w);
      offset.rotation = Fade(angle, (angle - earlier) * rate, duration);
    }
    offset.scale = was[i].scale - to[i].scale;
    offset.size = Fade(1.0f, 0.0f, duration);
  }
}

void PoseTransition::Apply(LocalPose& pose, float dt) {
  if (!IsActive()) {
    return;
  }
  elapsed_ += dt;
  if (elapsed_ >= duration_ || offsets_.size() != pose.size()) {
    Stop();
    return;
  }
  for (size_t i = 0; i < pose.size(); i++) {
    const Offset& offset = offsets_[i];
    pose[i].position += offset.way * offset.position.At(elapsed_);
    pose[i].rotation = glm::normalize(
        pose[i].rotation *
        glm::angleAxis(offset.rotation.At(elapsed_), offset.axis));
    pose[i].scale += offset.scale * offset.size.At(elapsed_);
  }
}

float PoseTransition::Progress() const {
  return IsActive() ? glm::clamp(elapsed_ / duration_, 0.0f, 1.0f) : 1.0f;
}

}  // namespace wiesel
