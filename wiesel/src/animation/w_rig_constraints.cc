//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "animation/w_rig_constraints.h"

#include "math/w_math.h"

namespace wiesel {

namespace {

const glm::vec3 kUp = glm::vec3(0.0f, 1.0f, 0.0f);

glm::vec3 Direction(const glm::vec3& v, const glm::vec3& fallback) {
  float length = glm::length(v);
  return length > 1e-6f ? v / length : fallback;
}

// The shortest turn from one direction to another.
glm::quat Swing(const glm::vec3& from, const glm::vec3& to) {
  return glm::normalize(glm::rotation(from, to));
}

struct Solver {
  const NodeHierarchy& hierarchy;
  const LocalPose& rest;
  const NumberSource& number;
  std::span<const ReachTarget> targets;
  ModelPose& pose;

  void Apply(const TurnConstraint& turn, float weight) {
    float angle = glm::radians(number(turn.parameter, 0.0f)) * turn.scale;
    glm::vec3 axis = Direction(turn.axis, kUp);
    for (const BoneWeight& bone : turn.bones) {
      int32_t node = hierarchy.FindNode(bone.bone);
      if (node >= 0) {
        pose.Turn(node, glm::angleAxis(angle * bone.weight * weight, axis));
      }
    }
  }

  void Reach(const ReachConstraint& reach, float weight,
             const glm::vec3& position, const glm::quat* rotation) {
    int32_t end = hierarchy.FindNode(reach.bone);
    int32_t lower = end < 0 ? -1 : pose.Parent(end);
    int32_t upper = lower < 0 ? -1 : pose.Parent(lower);
    if (upper < 0 || weight <= 0.0f) {
      return;
    }
    const std::array<int32_t, 3> limb = {upper, lower, end};
    std::array<glm::quat, 3> before;
    for (size_t i = 0; i < limb.size(); i++) {
      before[i] = pose.Local(limb[i]).rotation;
    }

    glm::quat turned = pose.At(end).rotation;
    if (rotation) {
      turned = glm::slerp(turned, *rotation, reach.rotation_weight);
    }
    SolveLimb(pose, end, position, reach.pole);
    if (rotation && reach.twist > 0.0f) {
      // How the forearm would be turned with an untwisted wrist, then swung
      // to where it has to point.
      glm::quat straight =
          glm::normalize(turned * glm::conjugate(rest[end].rotation));
      glm::vec3 along =
          Direction(pose.At(end).position - pose.At(lower).position, kUp);
      glm::vec3 bone = Direction(pose.Local(end).position, kUp);
      glm::quat untwisted = Swing(straight * bone, along) * straight;
      pose.SetRotation(
          lower, glm::slerp(pose.At(lower).rotation, untwisted, reach.twist));
    }
    pose.SetRotation(end, turned);

    // With less weight every joint stays behind, so that neither the target
    // nor the pole makes the limb jump when they set in.
    if (weight < 1.0f) {
      for (size_t i = 0; i < limb.size(); i++) {
        pose.SetLocalRotation(
            limb[i],
            glm::slerp(before[i], pose.Local(limb[i]).rotation, weight));
      }
    }
  }

  void Reach(const ReachConstraint& reach, float weight,
             const ReachTarget& target) {
    Reach(reach, weight * target.weight, target.position,
          target.rotation ? &*target.rotation : nullptr);
  }

  void Apply(const std::string& name, const ReachConstraint& reach,
             float weight) {
    for (const ReachTarget& target : targets) {
      if (target.name == name) {
        Reach(reach, weight, target);
        return;
      }
    }
    int32_t node = hierarchy.FindNode(reach.target);
    if (node >= 0) {
      NodeTransform to = Compose(
          pose.At(node), {reach.position, math::EulerToQuat(reach.rotation)});
      Reach(reach, weight, to.position, &to.rotation);
    }
  }

  void Apply(const FeetConstraint& feet, float weight) {
    float stride = number(feet.stride_parameter, 1.0f);
    float heading = glm::radians(number(feet.heading_parameter, 0.0f));
    glm::vec3 way(std::sin(heading), 0.0f, std::cos(heading));
    LocalPose standing = rest;
    ModelPose stand(hierarchy, standing);
    for (const std::string& bone : feet.bones) {
      int32_t foot = hierarchy.FindNode(bone);
      if (foot < 0) {
        continue;
      }
      glm::vec3 at = pose.At(foot).position;
      glm::vec3 to = at + way * (glm::dot(at, way) * (stride - 1.0f));
      if (feet.stay_above_ground) {
        to.y = std::max(to.y, stand.At(foot).position.y);
      }
      glm::quat turned = pose.At(foot).rotation;
      SolveLimb(pose, foot, glm::mix(at, to, weight), glm::vec3(0.0f));
      pose.SetRotation(foot, turned);
    }
  }
};

}  // namespace

float NumberOf(const AnimParams& parameters, const std::string& name,
               float fallback) {
  auto it = parameters.find(name);
  if (it == parameters.end()) {
    return fallback;
  }
  switch (it->second.type) {
    case AnimParamType::Int:
      return static_cast<float>(it->second.i);
    case AnimParamType::Float:
      return it->second.f;
    default:
      return it->second.b ? 1.0f : 0.0f;
  }
}

void SolveLimb(ModelPose& pose, int32_t end, glm::vec3 target, glm::vec3 pole) {
  int32_t lower = pose.Parent(end);
  int32_t upper = lower < 0 ? -1 : pose.Parent(lower);
  if (upper < 0) {
    return;
  }
  glm::vec3 a = pose.At(upper).position;
  glm::vec3 b = pose.At(lower).position;
  glm::vec3 c = pose.At(end).position;
  float first = glm::distance(a, b);
  float second = glm::distance(b, c);
  if (first < 1e-6f || second < 1e-6f || glm::distance(c, target) < 1e-6f) {
    // Nothing to bend, or already there. A pole still turns the elbow.
    if (first < 1e-6f || second < 1e-6f || pole == glm::vec3(0.0f)) {
      return;
    }
  }
  glm::vec3 way = Direction(target - a, Direction(c - a, -kUp));
  // Never quite straight, which would leave the joint without a side.
  float far = glm::clamp(glm::distance(target, a),
                         1.002f * std::abs(first - second) + 1e-5f,
                         0.998f * (first + second));

  glm::vec3 side = pole;
  if (side == glm::vec3(0.0f)) {
    side = Swing(Direction(c - a, way), way) * (b - a);
  }
  side -= way * glm::dot(side, way);
  if (glm::length(side) < 1e-5f) {
    side = std::abs(way.y) < 0.9f ? kUp : glm::vec3(0.0f, 0.0f, 1.0f);
    side -= way * glm::dot(side, way);
  }
  side = glm::normalize(side);

  float along = (first * first - second * second + far * far) / (2.0f * far);
  float out = std::sqrt(std::max(0.0f, first * first - along * along));
  glm::vec3 joint = a + way * along + side * out;
  pose.Turn(upper, Swing((b - a) / first, Direction(joint - a, way)));
  glm::vec3 from = pose.At(end).position - pose.At(lower).position;
  pose.Turn(lower,
            Swing(Direction(from, way), Direction(a + way * far - joint, way)));
}

void ApplyConstraints(const NodeHierarchy& hierarchy, const LocalPose& rest,
                      const AnimationController* controller,
                      const NumberSource& number,
                      std::span<const ReachTarget> targets, LocalPose& pose) {
  if ((!controller || controller->constraints.empty()) && targets.empty()) {
    return;
  }
  ModelPose placed(hierarchy, pose);
  Solver solver{hierarchy, rest, number, targets, placed};
  std::set<std::string> known;
  if (controller) {
    for (const RigConstraint& constraint : controller->constraints) {
      float weight =
          constraint.weight * number(constraint.weight_parameter, 1.0f);
      if (const auto* reach =
              std::get_if<ReachConstraint>(&constraint.settings)) {
        known.insert(constraint.name);
        solver.Apply(constraint.name, *reach, weight);
      } else if (const auto* turn =
                     std::get_if<TurnConstraint>(&constraint.settings)) {
        solver.Apply(*turn, weight);
      } else {
        solver.Apply(std::get<FeetConstraint>(constraint.settings), weight);
      }
    }
  }
  for (const ReachTarget& target : targets) {
    if (!known.contains(target.name)) {
      ReachConstraint reach;
      reach.bone = target.name;
      solver.Reach(reach, 1.0f, target);
    }
  }
}

}  // namespace wiesel
