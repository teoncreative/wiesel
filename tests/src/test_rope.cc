//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

//
// The rope: a chain of distance constraints, anchored to the world at one end
// and to the payload at the other, with a winch that shortens the rest length.
//
// One constraint per entity is what shapes the chain. Segment i owns the link
// back to segment i-1, segment 0 owns the link to the world, and the payload
// owns the last link. That is exactly one constraint per body, which is the
// most the component allows.
//
// A rope needs the solver turned up. Constraint error travels one link per
// iteration, so at Jolt's default two position steps a twenty segment chain
// hangs about twice its own length while every individual link is rigid. These
// use 20 and 16, where the stretch is around a fifth and the extra iterations
// have stopped buying much.
//

#include "physics/w_constraint.h"
#include "w_test.h"
#include "w_test_scene.h"

using namespace wiesel;
using namespace wiesel::test;

namespace {

struct Rope {
  std::vector<Entity> segments;
  Entity payload;
};

// Segments hang straight down from `anchor`, spaced by `segment_length`, so
// the chain starts at its rest length rather than snapping taut on frame one.
Rope MakeRope(Scene& scene, const glm::vec3& anchor, int count,
              float segment_length, float segment_mass, float payload_mass) {
  Rope rope;
  scene.GetPhysicsWorld().SetSolverIterations(20, 16);

  for (int i = 0; i < count; i++) {
    float y = anchor.y - segment_length * static_cast<float>(i + 1);
    Entity segment = MakeBox(scene, {anchor.x, y, anchor.z}, 0.05f,
                             segment_mass);
    auto& constraint = segment.AddComponent<ConstraintComponent>();
    constraint.type = ConstraintType::Distance;
    constraint.min_distance = 0.0f;
    constraint.max_distance = segment_length;

    if (i == 0) {
      // A zero target is the world, which is how one end gets pinned.
      constraint.anchor_b = anchor;
    } else {
      constraint.target = rope.segments[i - 1].GetUUID();
    }
    rope.segments.push_back(segment);
  }

  float payload_y = anchor.y - segment_length * static_cast<float>(count + 1);
  rope.payload = MakeBox(scene, {anchor.x, payload_y, anchor.z}, 0.25f,
                         payload_mass);
  auto& tail = rope.payload.AddComponent<ConstraintComponent>();
  tail.type = ConstraintType::Distance;
  tail.target = rope.segments.back().GetUUID();
  tail.min_distance = 0.0f;
  tail.max_distance = segment_length;

  return rope;
}

// Reels in by shortening every link, which is what the winch does.
void Winch(Rope& rope, float new_length) {
  for (Entity& segment : rope.segments) {
    auto& constraint = segment.GetComponent<ConstraintComponent>();
    constraint.SetDistanceRuntime(constraint.min_distance, new_length);
  }
  auto& tail = rope.payload.GetComponent<ConstraintComponent>();
  tail.SetDistanceRuntime(tail.min_distance, new_length);
}

}  // namespace

// A rope has to hold its payload up. Twenty links at 0.25m reach 5.25m below
// the anchor, so a payload starting there should stay around there rather than
// falling through.
WIESEL_TEST(RopeHoldsPayloadAtItsLength) {
  Scene scene;
  SetUpScene(scene, 1.0f / 120.0f);

  Rope rope = MakeRope(scene, {0.0f, 10.0f, 0.0f}, 20, 0.25f, 1.0f, 20.0f);
  StepN(scene, 900, 1.0f / 120.0f);

  float y = rope.payload.GetComponent<TransformComponent>().GetPosition().y;
  // 21 links of 0.25 from y = 10 is 4.75 with no stretch at all. A chain
  // carrying 20kg stretches some, so this asks that it hangs at roughly the
  // right depth rather than at an exact one.
  EXPECT_GT(y, 3.6f);
  EXPECT_LT(y, 5.0f);
}

// The winch. Shortening the links has to lift the payload, and has to do it
// through the live path rather than by rebuilding, which is what makes it
// usable every frame.
WIESEL_TEST(WinchLiftsThePayload) {
  Scene scene;
  SetUpScene(scene, 1.0f / 120.0f);

  Rope rope = MakeRope(scene, {0.0f, 10.0f, 0.0f}, 20, 0.25f, 1.0f, 20.0f);
  StepN(scene, 600, 1.0f / 120.0f);

  float hanging_y =
      rope.payload.GetComponent<TransformComponent>().GetPosition().y;

  // Reel in over time the way a hand winch does, rather than in one jump.
  for (int i = 0; i < 100; i++) {
    Winch(rope, 0.25f - 0.0015f * static_cast<float>(i + 1));
    StepN(scene, 6, 1.0f / 120.0f);
  }
  StepN(scene, 600, 1.0f / 120.0f);

  float winched_y =
      rope.payload.GetComponent<TransformComponent>().GetPosition().y;
  // Reeling 21 links from 0.25 to 0.10 takes up 3.15m of rope. Stretch eats
  // into that, so the bar is set at half.
  EXPECT_GT(winched_y - hanging_y, 1.5f);
}

// Changing the distance on a live constraint must not tear it down. A rebuild
// per winch tick would drop the solver state every frame and cost twenty
// constraint constructions, and the rope would judder rather than reel.
WIESEL_TEST(WinchDoesNotRebuildTheConstraint) {
  Scene scene;
  SetUpScene(scene);

  Entity box = MakeBox(scene, {0.0f, 5.0f, 0.0f}, 0.5f, 1.0f);
  auto& constraint = box.AddComponent<ConstraintComponent>();
  constraint.type = ConstraintType::Distance;
  constraint.anchor_b = {0.0f, 7.0f, 0.0f};
  constraint.min_distance = 0.0f;
  constraint.max_distance = 2.0f;
  StepN(scene, 30);

  ConstraintComponent& live = box.GetComponent<ConstraintComponent>();
  EXPECT_TRUE(live.constraint_ptr != nullptr);
  void* before = live.constraint_ptr;

  live.SetDistanceRuntime(0.0f, 1.0f);
  EXPECT_TRUE(!live.needs_rebuild);
  StepN(scene, 60);

  // Same Jolt constraint, and the new limit actually took hold.
  EXPECT_TRUE(box.GetComponent<ConstraintComponent>().constraint_ptr == before);
  EXPECT_GT(box.GetComponent<TransformComponent>().GetPosition().y, 5.5f);
}

// The rope is a chain, so a link that breaks has to drop everything below it
// rather than leaving the payload hanging from nothing.
WIESEL_TEST(BreakingALinkDropsThePayload) {
  Scene scene;
  SetUpScene(scene, 1.0f / 120.0f);

  Rope rope = MakeRope(scene, {0.0f, 10.0f, 0.0f}, 8, 0.25f, 0.5f, 300.0f);

  // Far below what 300kg asks of it.
  rope.segments[4].GetComponent<ConstraintComponent>().break_force = 5.0f;

  StepN(scene, 400, 1.0f / 120.0f);

  EXPECT_TRUE(rope.segments[4].GetComponent<ConstraintComponent>().broken);
  EXPECT_LT(rope.payload.GetComponent<TransformComponent>().GetPosition().y,
            2.0f);
}
