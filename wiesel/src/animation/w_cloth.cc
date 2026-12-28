//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "animation/w_cloth.h"

#include "math/w_math.h"

namespace wiesel {

namespace {

constexpr float kGravity = 9.81f;
constexpr float kStep = 1.0f / 120.0f;
// A slow frame does not have to be caught up with.
constexpr int kMaxSteps = 10;
constexpr int kRounds = 5;
// A rig that is this far away after one frame was put there.
constexpr float kTeleport = 1.5f;
// How close neighbors may get, next to how far apart they are at rest.
constexpr float kFolded = 0.35f;

glm::vec3 InWorld(const glm::mat4& world, const glm::vec3& at) {
  return glm::vec3(world * glm::vec4(at, 1.0f));
}

// Where along a line the closest place to a point is, from 0 to 1.
float Along(const glm::vec3& a, const glm::vec3& b, const glm::vec3& at) {
  glm::vec3 way = b - a;
  float square = glm::dot(way, way);
  return square > 1e-12f
             ? glm::clamp(glm::dot(at - a, way) / square, 0.0f, 1.0f)
             : 0.0f;
}

// `way` turned back toward `rest` until it is no further than `most` from it.
glm::vec3 Limited(const glm::vec3& way, const glm::vec3& rest, float most) {
  const glm::vec3 from = math::Direction(rest, {0.0f, -1.0f, 0.0f});
  const glm::vec3 to = math::Direction(way, from);
  const float angle = std::acos(glm::clamp(glm::dot(from, to), -1.0f, 1.0f));
  if (angle <= most) {
    return way;
  }
  const glm::quat turn = glm::slerp(glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
                                    math::Swing(from, to), most / angle);
  return glm::length(way) * (turn * from);
}

}  // namespace

ClothSimulation::Cloth ClothSimulation::Build(const NodeHierarchy& hierarchy,
                                              const LocalPose& bound,
                                              const ClothConstraint& settings) {
  Cloth cloth;
  cloth.settings = settings;
  LocalPose pose = bound;
  const ModelPose placed(hierarchy, pose);

  // The points of every strand, from the top down.
  std::vector<std::vector<int32_t>> strands;
  for (const std::string& name : settings.strands) {
    int32_t node = hierarchy.FindNode(name);
    if (node < 0 || placed.Parent(node) < 0) {
      continue;
    }
    std::vector<int32_t> strand;
    Point point;
    point.body = placed.Parent(node);
    while (node >= 0) {
      point.node = node;
      point.above = strand.empty() ? -1 : strand.back();
      if (point.above >= 0) {
        point.length =
            glm::distance(placed.At(node).position,
                          placed.At(cloth.points[point.above].node).position);
        cloth.probes.push_back(
            {point.above, static_cast<int32_t>(cloth.points.size())});
      }
      strand.push_back(static_cast<int32_t>(cloth.points.size()));
      cloth.points.push_back(point);
      int32_t below = -1;
      for (size_t i = node + 1; i < placed.size() && below < 0; i++) {
        if (placed.Parent(static_cast<int32_t>(i)) == node) {
          below = static_cast<int32_t>(i);
        }
      }
      node = below;
    }
    for (size_t k = 1; k < strand.size(); k++) {
      cloth.points[strand[k]].tension =
          static_cast<float>(strand.size() - 1) / static_cast<float>(k);
    }
    cloth.probes.push_back({strand.back(), -1});
    strands.push_back(std::move(strand));
  }

  size_t pairs = strands.size() < 2 ? 0 : strands.size() - 1;
  if (settings.closed && strands.size() > 2) {
    pairs = strands.size();
  }
  for (size_t i = 0; i < pairs; i++) {
    const auto& left = strands[i];
    const auto& right = strands[(i + 1) % strands.size()];
    for (size_t k = 1; k < std::min(left.size(), right.size()); k++) {
      float length =
          glm::distance(placed.At(cloth.points[left[k]].node).position,
                        placed.At(cloth.points[right[k]].node).position);
      cloth.links.push_back({left[k], right[k], length});
      cloth.probes.push_back({left[k], right[k]});
    }
  }

  for (const ClothConstraint::Body& body : settings.bodies) {
    Capsule capsule;
    capsule.from = hierarchy.FindNode(body.from);
    capsule.to = hierarchy.FindNode(body.to);
    capsule.radius = body.radius;
    capsule.end_radius = body.end_radius;
    if (capsule.from < 0 || capsule.to < 0) {
      continue;
    }
    glm::vec3 a = placed.At(capsule.from).position;
    glm::vec3 b = placed.At(capsule.to).position;
    for (const Probe& probe : cloth.probes) {
      glm::vec3 at = placed.At(cloth.points[probe.a].node).position;
      if (probe.b >= 0) {
        at = 0.5f * (at + placed.At(cloth.points[probe.b].node).position);
      }
      float along = Along(a, b, at);
      float radius = glm::mix(body.radius, body.end_radius, along);
      float free = glm::distance(at, glm::mix(a, b, along));
      cloth.room.push_back(radius > free ? free / radius : 1.0f);
    }
    cloth.capsules.push_back(capsule);
  }
  return cloth;
}

void ClothSimulation::Follow(Cloth& cloth, const ModelPose& bound,
                             const ModelPose& placed, const glm::mat4& world) {
  const float scale = glm::length(glm::vec3(world[1]));
  const glm::quat turned = NodeTransform::FromMatrix(world).rotation;
  const glm::vec3 down(0.0f, -kGravity * scale, 0.0f);
  // Takes what was a frame ago along with the rig, but for the share of the
  // way that is felt. It goes around with a turn, not straight through the
  // body.
  const float taken = 1.0f - glm::clamp(cloth.settings.inertia, 0.0f, 1.0f);
  const NodeTransform before = NodeTransform::FromMatrix(cloth.world);
  const glm::quat turn =
      glm::slerp(glm::quat(1.0f, 0.0f, 0.0f, 0.0f),
                 turned * glm::conjugate(before.rotation), taken);
  const glm::vec3 center =
      glm::mix(before.position, glm::vec3(world[3]), taken);
  auto carried = [&before, &turn, &center](const glm::vec3& at) {
    return center + turn * (at - before.position);
  };
  cloth.world = world;
  bool jumped = !cloth.started;
  for (Point& point : cloth.points) {
    glm::vec3 posed = InWorld(world, placed.At(point.node).position);
    jumped = jumped || glm::distance(point.posed, posed) > kTeleport * scale;
    point.posed_before = carried(point.posed);
    point.posed = posed;
    point.at = carried(point.at);
    point.velocity = turn * point.velocity;
    glm::quat leaning = turned * placed.At(point.body).rotation *
                        glm::conjugate(bound.At(point.body).rotation);
    point.pull = down - leaning * down;
  }
  for (Capsule& capsule : cloth.capsules) {
    capsule.a_before = carried(capsule.a);
    capsule.b_before = carried(capsule.b);
    capsule.a = InWorld(world, placed.At(capsule.from).position);
    capsule.b = InWorld(world, placed.At(capsule.to).position);
  }
  if (!jumped) {
    return;
  }
  for (Point& point : cloth.points) {
    point.posed_before = point.posed;
    point.at = point.posed;
    point.velocity = glm::vec3(0.0f);
  }
  for (Capsule& capsule : cloth.capsules) {
    capsule.a_before = capsule.a;
    capsule.b_before = capsule.b;
  }
  cloth.started = true;
}

void ClothSimulation::KeepOut(Cloth& cloth, float scale, float done) {
  for (size_t c = 0; c < cloth.capsules.size(); c++) {
    const Capsule& capsule = cloth.capsules[c];
    const glm::vec3 a = glm::mix(capsule.a_before, capsule.a, done);
    const glm::vec3 b = glm::mix(capsule.b_before, capsule.b, done);
    for (size_t i = 0; i < cloth.probes.size(); i++) {
      const Probe& probe = cloth.probes[i];
      Point& first = cloth.points[probe.a];
      Point* second = probe.b < 0 ? nullptr : &cloth.points[probe.b];
      glm::vec3 at = second ? 0.5f * (first.at + second->at) : first.at;
      float along = Along(a, b, at);
      glm::vec3 out = at - glm::mix(a, b, along);
      float radius = glm::mix(capsule.radius, capsule.end_radius, along) *
                     scale * cloth.room[c * cloth.probes.size() + i];
      float distance = glm::length(out);
      if (distance >= radius || distance < 1e-6f) {
        continue;
      }
      glm::vec3 push = out * ((radius - distance) / distance);
      if (first.above < 0) {
        // Held by the body, so the other end goes twice as far.
        push *= 2.0f;
      } else {
        first.at += push;
      }
      if (second) {
        second->at += push;
      }
    }
  }
}

void ClothSimulation::Step(Cloth& cloth, float scale, float done, float seconds,
                           float delta_time) {
  const ClothConstraint& settings = cloth.settings;
  std::vector<glm::vec3> before(cloth.points.size());
  // Points come after the one above them, which has moved on by then.
  for (size_t i = 0; i < cloth.points.size(); i++) {
    Point& point = cloth.points[i];
    before[i] = point.at;
    glm::vec3 posed = glm::mix(point.posed_before, point.posed, done);
    if (point.above < 0) {
      point.at = posed;
      continue;
    }
    const Point& above = cloth.points[point.above];
    // Hangs from the point above the way it hangs in the animation.
    glm::vec3 home =
        above.at + posed - glm::mix(above.posed_before, above.posed, done);
    glm::vec3 carried = (point.posed - point.posed_before) / delta_time;
    const float stiffness = settings.stiffness * point.tension;
    glm::vec3 force = point.pull + stiffness * (home - point.at) +
                      settings.damping * carried;
    point.velocity = (point.velocity + seconds * force) /
                     (1.0f + seconds * (settings.damping + settings.air) +
                      seconds * seconds * stiffness);
    point.at += seconds * point.velocity;
    if (settings.swing < 180.0f) {
      point.at = above.at + Limited(point.at - above.at, home - above.at,
                                    glm::radians(settings.swing));
    }
  }
  for (int round = 0; round < kRounds; round++) {
    for (Point& point : cloth.points) {
      if (point.above < 0) {
        continue;
      }
      Point& above = cloth.points[point.above];
      glm::vec3 way = point.at - above.at;
      float length = glm::length(way);
      if (length < 1e-6f) {
        continue;
      }
      glm::vec3 fix = way * ((point.length * scale - length) / length);
      if (above.above < 0) {
        point.at += fix;
      } else {
        point.at += 0.5f * fix;
        above.at -= 0.5f * fix;
      }
    }
    for (const Link& link : cloth.links) {
      Point& a = cloth.points[link.a];
      Point& b = cloth.points[link.b];
      glm::vec3 way = b.at - a.at;
      float length = glm::length(way);
      float wanted = glm::clamp(length, kFolded * link.length * scale,
                                link.length * scale);
      if (length < 1e-6f || length == wanted) {
        continue;
      }
      glm::vec3 fix = way * (0.5f * (wanted - length) / length);
      a.at -= fix;
      b.at += fix;
    }
    KeepOut(cloth, scale, done);
  }
  for (size_t i = 0; i < cloth.points.size(); i++) {
    cloth.points[i].velocity = (cloth.points[i].at - before[i]) / seconds;
  }
}

void ClothSimulation::Bend(const Cloth& cloth, const glm::mat4& world,
                           float weight, ModelPose& placed) {
  const glm::mat4 to_model = glm::inverse(world);
  for (const Point& point : cloth.points) {
    if (point.above < 0) {
      continue;
    }
    int32_t node = cloth.points[point.above].node;
    glm::vec3 start = placed.At(node).position;
    glm::vec3 from = placed.At(point.node).position - start;
    glm::vec3 to = InWorld(to_model, point.at) - start;
    glm::vec3 way = math::Direction(from, {0.0f, -1.0f, 0.0f});
    glm::quat turn = math::Swing(way, math::Direction(to, way));
    placed.Turn(node, glm::slerp(glm::quat(1.0f, 0.0f, 0.0f, 0.0f), turn,
                                 glm::clamp(weight, 0.0f, 1.0f)));
  }
}

void ClothSimulation::Update(const NodeHierarchy& hierarchy,
                             const LocalPose& bound,
                             const AnimationController* controller,
                             const NumberSource& number, const glm::mat4& world,
                             float delta_time, LocalPose& pose) {
  PROFILE_ZONE_SCOPED_N("ClothSimulation::Update");
  std::vector<const RigConstraint*> wanted;
  if (controller) {
    for (const RigConstraint& constraint : controller->constraints) {
      if (std::holds_alternative<ClothConstraint>(constraint.settings)) {
        wanted.push_back(&constraint);
      }
    }
  }
  cloths_.resize(wanted.size());
  if (wanted.empty()) {
    return;
  }

  LocalPose made = bound;
  const ModelPose standing(hierarchy, made);
  ModelPose placed(hierarchy, pose);
  const float scale = glm::length(glm::vec3(world[1]));
  const int steps = glm::clamp(
      static_cast<int>(std::ceil(delta_time / kStep - 1e-3f)), 0, kMaxSteps);
  for (size_t i = 0; i < wanted.size(); i++) {
    const auto& settings = std::get<ClothConstraint>(wanted[i]->settings);
    Cloth& cloth = cloths_[i];
    // Compared by what is in it, since an editor changes it while it moves.
    if (!cloth.started || cloth.settings != settings) {
      cloth = Build(hierarchy, bound, settings);
    }
    Follow(cloth, standing, placed, world);
    for (int step = 1; step <= steps; step++) {
      Step(cloth, scale, static_cast<float>(step) / static_cast<float>(steps),
           std::min(kStep, delta_time / static_cast<float>(steps)), delta_time);
    }
    Bend(cloth, world,
         wanted[i]->weight * number(wanted[i]->weight_parameter, 1.0f), placed);
  }
}

}  // namespace wiesel
