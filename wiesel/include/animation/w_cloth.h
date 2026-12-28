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

#include "animation/w_rig_constraints.h"

namespace wiesel {

// The skirts, capes and hair of a rig, see ClothConstraint. They live in the
// world, so they swing when the rig walks, turns or stops, as far as
// ClothConstraint::inertia lets them.
class ClothSimulation {
 public:
  // Moves on by `delta_time` and turns the strands in `pose` to where they
  // are then. `bound` is the stance the cloth was made in, `world` places
  // the rig.
  void Update(const NodeHierarchy& hierarchy, const LocalPose& bound,
              const AnimationController* controller, const NumberSource& number,
              const glm::mat4& world, float delta_time, LocalPose& pose);

  bool IsActive() const { return !cloths_.empty(); }

 private:
  // A joint of a strand. The first one is held by the body.
  struct Point {
    int32_t node = -1;
    int32_t above = -1;  // the point before it, none for the first
    int32_t body = -1;   // the node the strand hangs from
    float length = 0.0f;
    // How much tighter it is than the end of its strand. The weight of all
    // that hangs below pulls the upper part straight.
    float tension = 1.0f;
    glm::vec3 at = glm::vec3(0.0f);
    glm::vec3 velocity = glm::vec3(0.0f);
    // Where the animation has it, now and a frame ago.
    glm::vec3 posed = glm::vec3(0.0f);
    glm::vec3 posed_before = glm::vec3(0.0f);
    // What gravity does beyond what the shape at rest already holds.
    glm::vec3 pull = glm::vec3(0.0f);
  };

  // Keeps neighboring strands together.
  struct Link {
    int32_t a = -1;
    int32_t b = -1;
    float length = 0.0f;
  };

  struct Capsule {
    int32_t from = -1;
    int32_t to = -1;
    float radius = 0.0f;
    float end_radius = 0.0f;
    glm::vec3 a = glm::vec3(0.0f);
    glm::vec3 b = glm::vec3(0.0f);
    glm::vec3 a_before = glm::vec3(0.0f);
    glm::vec3 b_before = glm::vec3(0.0f);
  };

  // What must not be inside the body: a point, or the middle between two.
  struct Probe {
    int32_t a = -1;
    int32_t b = -1;
  };

  struct Cloth {
    ClothConstraint settings;
    std::vector<Point> points;
    std::vector<Link> links;
    std::vector<Capsule> capsules;
    std::vector<Probe> probes;
    // The share of its radius a capsule has for a probe, capsule by capsule.
    std::vector<float> room;
    glm::mat4 world = glm::mat4(1.0f);  // where the rig was a frame ago
    bool started = false;
  };

  static Cloth Build(const NodeHierarchy& hierarchy, const LocalPose& bound,
                     const ClothConstraint& settings);
  // Reads what the animation did since the last frame.
  static void Follow(Cloth& cloth, const ModelPose& bound,
                     const ModelPose& placed, const glm::mat4& world);
  static void Step(Cloth& cloth, float scale, float done, float seconds,
                   float delta_time);
  static void KeepOut(Cloth& cloth, float scale, float done);
  static void Bend(const Cloth& cloth, const glm::mat4& world, float weight,
                   ModelPose& placed);

  std::vector<Cloth> cloths_;
};

}  // namespace wiesel
