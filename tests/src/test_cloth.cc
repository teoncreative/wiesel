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
#include "rendering/w_mesh.h"
#include "scene/w_components.h"
#include "w_test.h"

using namespace wiesel;

namespace {

constexpr int kStrands = 12;
constexpr int kJoints = 4;
constexpr float kRadius = 0.09f;
constexpr float kFrame = 1.0f / 60.0f;

const glm::vec3 kX = {1.0f, 0.0f, 0.0f};
const glm::vec3 kY = {0.0f, 1.0f, 0.0f};

glm::quat Turn(float degrees, glm::vec3 axis) {
  return glm::angleAxis(glm::radians(degrees), axis);
}

// Hips with two legs and a skirt that gets wider toward its hem.
class Dancer {
 public:
  explicit Dancer(float size = 1.0f) : size_(size) {
    Add("Hips", -1, {0.0f, 1.0f, 0.0f});
    for (float side : {-1.0f, 1.0f}) {
      std::string name = side < 0.0f ? "Left" : "Right";
      int32_t leg = Add(name + "UpLeg", 0, {0.1f * side, 0.95f, 0.0f});
      Add(name + "Leg", leg, {0.1f * side, 0.5f, 0.0f});
      cloth_.bodies.push_back(
          {name + "UpLeg", name + "Leg", kRadius * size, kRadius * size});
    }
    cloth_.bodies.push_back(
        {"LeftUpLeg", "RightUpLeg", kRadius * size, kRadius * size});
    for (int s = 0; s < kStrands; s++) {
      float angle = glm::two_pi<float>() * static_cast<float>(s) / kStrands;
      int32_t above = 0;
      for (int k = 0; k < kJoints; k++) {
        float out = 0.17f + 0.05f * static_cast<float>(k);
        std::string name =
            "Skirt" + std::to_string(s) + "-" + std::to_string(k);
        if (k == 0) {
          cloth_.strands.push_back(name);
        }
        above = Add(name, above,
                    {out * std::sin(angle),
                     1.0f - 0.12f * static_cast<float>(k),
                     out * std::cos(angle)});
      }
    }
    cloth_.closed = true;
    rest_ = RestPose(model_.node_hierarchy);
    pose_ = rest_;
  }

  ClothConstraint& cloth() { return cloth_; }

  // Where the hips are turned, and where the whole rig is.
  void Lean(const glm::quat& turn) { pose_[0].rotation = turn; }
  void Lift(const std::string& leg, float degrees) {
    pose_[model_.node_hierarchy.FindNode(leg)].rotation = Turn(-degrees, kX);
  }
  void Place(const glm::mat4& world) { world_ = world; }

  void Play(float seconds, float frame = kFrame) {
    AnimationController controller;
    controller.constraints.emplace_back().settings = cloth_;
    NumberSource number = [](const std::string&, float fallback) {
      return fallback;
    };
    for (float t = 0.0f; t < seconds - 1e-4f; t += frame) {
      shown_ = pose_;
      simulation_.Update(model_.node_hierarchy, rest_, &controller, number,
                         world_, frame, shown_);
    }
  }

  // A joint in the space of the model, as it is shown.
  glm::vec3 At(const std::string& name) const {
    return At(model_.node_hierarchy.FindNode(name), shown_);
  }
  glm::vec3 Joint(int strand, int k) const { return At(Named(strand, k)); }
  // How far all joints are from where the animation has them.
  float Moved() const {
    float most = 0.0f;
    ForEach([&](int s, int k) {
      int32_t node = model_.node_hierarchy.FindNode(Named(s, k));
      most = std::max(most, glm::distance(At(node, shown_), At(node, pose_)));
    });
    return most;
  }
  // How deep the skirt is inside the body between two joints.
  float Inside(const std::string& from, const std::string& to) const {
    glm::vec3 a = At(from);
    glm::vec3 b = At(to);
    float deepest = 0.0f;
    ForEach([&](int s, int k) {
      glm::vec3 at = Joint(s, k);
      float along = glm::clamp(
          glm::dot(at - a, b - a) / glm::dot(b - a, b - a), 0.0f, 1.0f);
      deepest = std::max(deepest, kRadius * size_ -
                                      glm::distance(at, glm::mix(a, b, along)));
    });
    return deepest;
  }

  static std::string Named(int strand, int k) {
    return "Skirt" + std::to_string(strand) + "-" + std::to_string(k);
  }

  template <typename Fn>
  static void ForEach(Fn&& visit) {
    for (int s = 0; s < kStrands; s++) {
      for (int k = 0; k < kJoints; k++) {
        visit(s, k);
      }
    }
  }

 private:
  int32_t Add(const std::string& name, int32_t parent, glm::vec3 at) {
    at *= size_;
    NodeInfo node;
    node.name = name;
    node.parent_index = parent;
    NodeTransform local;
    local.position = parent < 0 ? at : at - at_[parent];
    node.local_transform = local.ToMatrix();
    auto index = static_cast<int32_t>(at_.size());
    at_.push_back(at);
    model_.node_hierarchy.node_name_to_index[name] = index;
    model_.node_hierarchy.nodes.push_back(node);
    return index;
  }

  glm::vec3 At(int32_t node, const LocalPose& pose) const {
    std::vector<glm::mat4> nodes;
    ToModelSpace(model_.node_hierarchy, pose, nodes);
    return glm::vec3(nodes[node][3]);
  }

  float size_;
  Model model_;
  std::vector<glm::vec3> at_;
  ClothConstraint cloth_;
  ClothSimulation simulation_;
  LocalPose rest_;
  LocalPose pose_;
  LocalPose shown_;
  glm::mat4 world_ = glm::mat4(1.0f);
};

glm::mat4 PlacedAt(glm::vec3 at) {
  return glm::translate(glm::mat4(1.0f), at);
}

}  // namespace

WIESEL_TEST(ClothAtRestKeepsItsShape) {
  Dancer dancer;
  dancer.Place(PlacedAt({3.0f, 1.0f, -2.0f}) * glm::mat4_cast(Turn(50, kY)));
  dancer.Play(3.0f);
  EXPECT_LT(dancer.Moved(), 1e-3f);
}

WIESEL_TEST(ClothStaysBehindAndComesToRestAgain) {
  Dancer dancer;
  dancer.cloth().inertia = 1.0f;
  dancer.Play(0.1f);
  float behind = 0.0f;
  float x = 0.0f;
  for (int i = 0; i < 30; i++) {
    x += 4.0f * kFrame;
    dancer.Place(PlacedAt({x, 0.0f, 0.0f}));
    dancer.Play(kFrame);
    // Strand 9 is the one behind.
    behind = std::min(behind, dancer.Joint(9, 3).x + 0.32f);
  }
  EXPECT_LT(behind, -0.02f);
  dancer.Play(4.0f);
  EXPECT_LT(dancer.Moved(), 2e-3f);
}

// A skirt that falls behind a fast body turns inside out without a limit.
WIESEL_TEST(ClothSwingsOnlyAsFarAsItMay) {
  for (float swing : {30.0f, 180.0f}) {
    Dancer dancer;
    dancer.cloth().inertia = 1.0f;
    dancer.cloth().air = 30.0f;
    dancer.cloth().swing = swing;
    dancer.Play(0.1f);
    float most = 0.0f;
    float y = 0.0f;
    for (int i = 0; i < 20; i++) {
      y -= 6.0f * kFrame;
      dancer.Place(PlacedAt({0.0f, y, 0.0f}));
      dancer.Play(kFrame);
      for (int s = 0; s < kStrands; s++) {
        glm::vec3 way = dancer.Joint(s, 3) - dancer.Joint(s, 0);
        float down = glm::dot(glm::normalize(way), -kY);
        most = std::max(most, glm::degrees(std::acos(down)));
      }
    }
    // At rest the strands go 22.6 degrees outward.
    if (swing < 180.0f) {
      EXPECT_LT(most, 22.6f + swing + 3.0f);
    } else {
      EXPECT_LT(80.0f, most);
    }
    dancer.Play(9.0f);
    EXPECT_LT(dancer.Moved(), 2e-3f);
  }
}

// Characters go from standing to running within a frame.
WIESEL_TEST(ClothFeelsTheWayOfTheRigAsFarAsItsInertiaSays) {
  std::vector<float> moved;
  for (float inertia : {0.0f, 0.25f, 1.0f}) {
    Dancer dancer;
    dancer.cloth().inertia = inertia;
    dancer.Play(0.1f);
    float most = 0.0f;
    for (int i = 1; i <= 40; i++) {
      // Runs off at full speed and turns around at once after a while.
      float way = 6.0f * kFrame * static_cast<float>(i < 20 ? i : 40 - i);
      dancer.Place(PlacedAt({way, 0.0f, 0.0f}) *
                   glm::mat4_cast(Turn(i < 20 ? 90.0f : -90.0f, kY)));
      dancer.Play(kFrame);
      most = std::max(most, dancer.Moved());
      if (inertia < 1.0f) {
        // Turning around does not take it through the body.
        EXPECT_LT(dancer.Inside("LeftUpLeg", "RightUpLeg"), 0.012f);
        EXPECT_LT(dancer.Inside("LeftUpLeg", "LeftLeg"), 0.012f);
      }
    }
    moved.push_back(most);
  }
  EXPECT_LT(moved[0], 1e-3f);
  EXPECT_GT(moved[1], 0.02f);
  EXPECT_LT(moved[1], 0.8f * moved[2]);
}

WIESEL_TEST(LegsPushTheSkirtAway) {
  Dancer dancer;
  dancer.Play(0.1f);
  glm::vec3 before = dancer.Joint(0, 3);
  for (int i = 0; i <= 12; i++) {
    dancer.Lift("LeftUpLeg", 70.0f * static_cast<float>(i) / 12.0f);
    dancer.Play(kFrame);
    EXPECT_LT(dancer.Inside("LeftUpLeg", "LeftLeg"), 0.012f);
  }
  dancer.Play(1.0f);
  EXPECT_LT(dancer.Inside("LeftUpLeg", "LeftLeg"), 0.012f);
  EXPECT_GT(dancer.Joint(11, 3).z, before.z + 0.05f);
  dancer.Lift("LeftUpLeg", 0.0f);
  dancer.Play(4.0f);
  EXPECT_LT(dancer.Moved(), 2e-3f);
}

WIESEL_TEST(ClothHangsDownFromLeaningHips) {
  Dancer dancer;
  dancer.cloth().bodies.clear();
  dancer.Lean(Turn(40.0f, kX));
  dancer.Play(5.0f);
  glm::vec3 way = dancer.Joint(6, 3) - dancer.Joint(6, 0);
  glm::vec3 stiff = Turn(40.0f, kX) * glm::vec3(0.0f, -0.36f, -0.15f);
  EXPECT_LT(glm::normalize(way).y, glm::normalize(stiff).y - 0.02f);
}

WIESEL_TEST(StrandsKeepTheirLengthAndNeighborsStayTogether) {
  Dancer dancer;
  float x = 0.0f;
  for (int i = 0; i < 120; i++) {
    // Runs, stops and spins with kicking legs.
    x += (i % 40 < 25 ? 6.0f : 0.0f) * kFrame;
    float beat = std::sin(static_cast<float>(i) * 0.35f);
    dancer.Lift("LeftUpLeg", 60.0f * beat);
    dancer.Lift("RightUpLeg", -60.0f * beat);
    dancer.Place(PlacedAt({x, 0.0f, 0.0f}) *
                 glm::mat4_cast(Turn(static_cast<float>(i * 9), kY)));
    dancer.Play(kFrame);
    Dancer::ForEach([&](int s, int k) {
      glm::vec3 at = dancer.Joint(s, k);
      EXPECT_TRUE(!std::isnan(at.x) && glm::length(at) < 3.0f);
      if (k == 0) {
        return;
      }
      EXPECT_NEAR(glm::distance(at, dancer.Joint(s, k - 1)), 0.13f, 1e-3f);
      float apart = 2.0f * (0.17f + 0.05f * static_cast<float>(k)) *
                    std::sin(glm::pi<float>() / kStrands);
      EXPECT_LT(glm::distance(at, dancer.Joint((s + 1) % kStrands, k)),
                1.6f * apart);
    });
  }
}

// A rig that is put somewhere else does not drag its skirt across the map.
WIESEL_TEST(ClothComesAlongWhenItsRigIsPutElsewhere) {
  Dancer dancer;
  dancer.Play(0.2f);
  dancer.Place(PlacedAt({50.0f, 0.0f, 20.0f}));
  dancer.Play(kFrame);
  EXPECT_LT(dancer.Moved(), 1e-3f);
}

WIESEL_TEST(ClothMovesAlikeAtEveryFrameRate) {
  std::vector<glm::vec3> hems;
  for (float frame : {1.0f / 30.0f, 1.0f / 60.0f, 1.0f / 144.0f}) {
    Dancer dancer;
    dancer.cloth().inertia = 1.0f;
    dancer.Play(0.1f, frame);
    for (float t = 0.0f; t < 0.5f; t += frame) {
      dancer.Place(PlacedAt({3.0f * (t + frame), 0.0f, 0.0f}));
      dancer.Play(frame, frame);
    }
    hems.push_back(dancer.Joint(9, 3));
  }
  EXPECT_LT(glm::distance(hems[0], hems[1]), 0.02f);
  EXPECT_LT(glm::distance(hems[2], hems[1]), 0.02f);
}

WIESEL_TEST(ClothOfABigRigMovesLikeThatOfASmallOne) {
  Dancer small;
  Dancer big(2.0f);
  small.Lift("LeftUpLeg", 60.0f);
  big.Lift("LeftUpLeg", 60.0f);
  small.Play(1.0f);
  big.Play(1.0f);
  Dancer drawn;
  drawn.Lift("LeftUpLeg", 60.0f);
  drawn.Place(glm::scale(glm::mat4(1.0f), glm::vec3(2.0f)));
  drawn.Play(1.0f);
  EXPECT_LT(glm::distance(drawn.Joint(11, 3), small.Joint(11, 3)), 1e-3f);
  EXPECT_LT(glm::distance(big.Joint(11, 3), 2.0f * small.Joint(11, 3)), 0.01f);
}

WIESEL_TEST(ClothWithoutTimeOrBonesIsNoTrouble) {
  Dancer dancer;
  dancer.cloth().strands.push_back("Nothing");
  dancer.cloth().bodies.push_back({"Nothing", "Hips", 1.0f, 1.0f});
  dancer.Play(1.0f, 1.0f);
  EXPECT_LT(dancer.Moved(), 1e-3f);
  dancer.cloth().strands.clear();
  dancer.Play(0.1f);
  EXPECT_LT(dancer.Moved(), 1e-6f);
}
