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
// The grab, which is the game's core verb. A spring-limited distance
// constraint runs between the player and the point on the object that was
// looked at, and walking away is what drags it. Nothing writes the object's
// transform.
//
// These pin the mechanism rather than the C# that drives it: a kinematic body
// stands in for the player, since what matters is that an anchor moving away
// pulls a heavy body after it.
//

#include "physics/w_constraint.h"
#include "w_test.h"
#include "w_test_scene.h"

using namespace wiesel;
using namespace wiesel::test;

namespace {

// The player stand-in. Kinematic so the test can move it by writing its
// transform, which is what the character controller effectively does through
// the solver.
Entity MakeHand(Scene& scene, const glm::vec3& position) {
  Entity entity = scene.CreateEntity("hand");
  entity.GetComponent<TransformComponent>().SetPosition(position);

  auto& collider = entity.AddComponent<BoxColliderComponent>();
  collider.half_extents = {0.1f, 0.1f, 0.1f};

  auto& rb = entity.AddComponent<RigidBodyComponent>();
  rb.type = RigidBodyType::Kinematic;
  return entity;
}

// A grab, as GrabScript builds it: distance constraint from the hand to a
// point on the object, slack up to the hold distance, spring on the limit.
ConstraintComponent& Grab(Entity& hand, Entity& target,
                          const glm::vec3& local_point,
                          float hold_distance = 1.5f) {
  auto& constraint = hand.AddComponent<ConstraintComponent>();
  constraint.type = ConstraintType::Distance;
  constraint.target = target.GetUUID();
  constraint.anchor_a = {0.0f, 0.0f, 0.0f};
  constraint.anchor_b = local_point;
  constraint.min_distance = 0.0f;
  constraint.max_distance = hold_distance;
  constraint.spring_frequency = 5.0f;
  constraint.spring_damping = 0.9f;
  return constraint;
}

// Walks the hand along +x one step at a time, which is what a player holding
// the grab key and walking away does.
void DragHand(Scene& scene, Entity& hand, float distance, int steps) {
  TransformComponent& transform = hand.GetComponent<TransformComponent>();
  float per_step = distance / static_cast<float>(steps);
  for (int i = 0; i < steps; i++) {
    glm::vec3 position = transform.GetPosition();
    position.x += per_step;
    transform.SetPosition(position);
    StepN(scene, 1);
  }
}

}  // namespace

// The whole point of the game in one assertion: walking away from a grabbed
// object drags it, without anything writing its transform.
WIESEL_TEST(GrabDragsHeavyBoxAlong) {
  Scene scene;
  SetUpScene(scene);
  MakeFloor(scene);

  Entity box = MakeBox(scene, {0.0f, 1.0f, 0.0f}, 0.5f, 200.0f);
  Entity hand = MakeHand(scene, {1.0f, 1.0f, 0.0f});
  StepN(scene, 5);

  Grab(hand, box, {0.5f, 0.0f, 0.0f});
  StepN(scene, 5);

  float start_x = box.GetComponent<TransformComponent>().GetPosition().x;
  DragHand(scene, hand, 6.0f, 240);

  float end_x = box.GetComponent<TransformComponent>().GetPosition().x;
  EXPECT_GT(end_x - start_x, 1.0f);
  // It should lag behind the hand rather than being carried at it, which is
  // the difference between hauling and levitating.
  EXPECT_LT(end_x, hand.GetComponent<TransformComponent>().GetPosition().x);
}

// A distance constraint with a zero minimum is a rope, not a rod. Closing the
// gap must not push the object, or the player could shove a crate around
// without the weight of it registering.
WIESEL_TEST(GrabDoesNotPushWhenSlack) {
  Scene scene;
  SetUpScene(scene);
  MakeFloor(scene);

  Entity box = MakeBox(scene, {3.0f, 1.0f, 0.0f}, 0.5f, 200.0f);
  Entity hand = MakeHand(scene, {0.0f, 1.0f, 0.0f});
  StepN(scene, 5);

  Grab(hand, box, {0.0f, 0.0f, 0.0f}, 4.0f);
  StepN(scene, 5);

  float start_x = box.GetComponent<TransformComponent>().GetPosition().x;
  DragHand(scene, hand, 2.0f, 120);

  float end_x = box.GetComponent<TransformComponent>().GetPosition().x;
  EXPECT_LT(std::fabs(end_x - start_x), 0.2f);
}

// Break force is what stops a player dragging something they should not be
// able to. Set below what the load needs and the grab has to give way.
WIESEL_TEST(GrabBreaksOnOverload) {
  Scene scene;
  SetUpScene(scene);
  MakeFloor(scene);

  Entity box = MakeBox(scene, {0.0f, 1.0f, 0.0f}, 0.5f, 5000.0f);
  Entity hand = MakeHand(scene, {1.0f, 1.0f, 0.0f});
  StepN(scene, 5);

  ConstraintComponent& constraint = Grab(hand, box, {0.0f, 0.0f, 0.0f});
  constraint.break_force = 50.0f;
  StepN(scene, 5);

  DragHand(scene, hand, 4.0f, 120);

  EXPECT_TRUE(!hand.HasComponent<ConstraintComponent>() ||
              hand.GetComponent<ConstraintComponent>().broken);
}

// Grabbing off-center has to turn the object, because that is what makes
// where you grab a decision rather than a formality.
WIESEL_TEST(OffCenterGrabRotatesObject) {
  Scene scene;
  SetUpScene(scene);
  MakeFloor(scene);

  Entity box = MakeBox(scene, {0.0f, 1.0f, 0.0f}, 0.5f, 60.0f);
  Entity hand = MakeHand(scene, {1.5f, 1.0f, 0.0f});
  StepN(scene, 5);

  // A corner rather than the middle of the face.
  Grab(hand, box, {0.5f, 0.0f, 0.5f});
  StepN(scene, 5);

  DragHand(scene, hand, 5.0f, 200);

  float yaw = box.GetComponent<TransformComponent>().GetRotation().y;
  EXPECT_GT(std::fabs(yaw), 2.0f);
}

// The same drag through the middle should keep the box facing forward, so the
// test above is measuring the off-center anchor rather than a box that spins
// whatever you do.
WIESEL_TEST(CenterGrabKeepsObjectStraight) {
  Scene scene;
  SetUpScene(scene);
  MakeFloor(scene);

  Entity box = MakeBox(scene, {0.0f, 1.0f, 0.0f}, 0.5f, 60.0f);
  Entity hand = MakeHand(scene, {1.5f, 1.0f, 0.0f});
  StepN(scene, 5);

  Grab(hand, box, {0.5f, 0.0f, 0.0f});
  StepN(scene, 5);

  DragHand(scene, hand, 5.0f, 200);

  float yaw = box.GetComponent<TransformComponent>().GetRotation().y;
  EXPECT_LT(std::fabs(yaw), 2.0f);
}
