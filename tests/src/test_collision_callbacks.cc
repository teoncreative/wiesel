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
// Collision callback tests, using a native behavior as the observer.
//
// Before the callbacks moved onto IBehavior these could not be written at
// all: dispatch went through a dynamic_cast to MonoBehavior, so nothing
// reachable without the scripting runtime ever received a collision.
//

#include "behavior/w_behavior.h"
#include "w_test.h"
#include "w_test_scene.h"

using namespace wiesel;
using namespace wiesel::test;

namespace {

// Records what it was told, so a test can assert on the dispatch rather than
// on physics state.
class RecordingBehavior : public IBehavior {
 public:
  RecordingBehavior(const std::string& name, Entity entity)
      : IBehavior(name, entity) {}

  void OnCollisionEnter(Entity other) override { enter_count++; }
  void OnCollisionStay(Entity other) override { stay_count++; }
  void OnCollisionExit(Entity other) override { exit_count++; }

  void OnCollisionEnterContact(Entity other, const glm::vec3& point,
                               const glm::vec3& normal,
                               float impulse) override {
    contact_count++;
    last_impulse = impulse;
    last_point = point;
    last_normal = normal;
  }

  void OnTriggerEnter(Entity other) override { trigger_enter_count++; }

  int enter_count = 0;
  int stay_count = 0;
  int exit_count = 0;
  int contact_count = 0;
  int trigger_enter_count = 0;
  float last_impulse = -1.0f;
  glm::vec3 last_point{0.0f};
  glm::vec3 last_normal{0.0f};
};

// Attaches a recording behavior to a falling box and returns both.
RecordingBehavior* MakeFallingBoxWithBehavior(Scene& scene, Entity& out_box,
                                              float height, float mass) {
  Entity entity = scene.CreateEntity("box");
  entity.GetComponent<TransformComponent>().SetPosition({0.0f, height, 0.0f});

  auto& collider = entity.AddComponent<BoxColliderComponent>();
  collider.half_extents = {0.5f, 0.5f, 0.5f};

  auto& rb = entity.AddComponent<RigidBodyComponent>();
  rb.type = RigidBodyType::Dynamic;
  rb.mass = mass;

  auto& behaviors = entity.AddComponent<BehaviorsComponent>();
  auto* behavior = new RecordingBehavior("recorder", entity);
  behaviors.behaviors_["recorder"] = behavior;

  out_box = entity;
  return behavior;
}

}  // namespace

// The headline: a plain C++ behavior now hears about collisions.
WIESEL_TEST(NativeBehaviorReceivesCollisionEnter) {
  Scene scene;
  SetUpScene(scene);
  MakeFloor(scene);

  Entity box;
  RecordingBehavior* recorder =
      MakeFallingBoxWithBehavior(scene, box, 3.0f, 10.0f);

  StepN(scene, 180);

  EXPECT_GT(recorder->enter_count, 0);
}

// Contact data has to arrive with it, since that is what the condition and
// damage system reads.
WIESEL_TEST(CollisionReportsANonZeroImpulse) {
  Scene scene;
  SetUpScene(scene);
  MakeFloor(scene);

  Entity box;
  RecordingBehavior* recorder =
      MakeFallingBoxWithBehavior(scene, box, 6.0f, 50.0f);

  StepN(scene, 180);

  EXPECT_GT(recorder->contact_count, 0);
  EXPECT_GT(recorder->last_impulse, 0.0f);
  // Landing on a floor at y = 0.5, so the contact is around there.
  EXPECT_NEAR(recorder->last_point.y, 0.5f, 0.6f);
}

// A heavier body dropped from the same height must report a larger impulse,
// or a damage threshold tuned against it would be meaningless.
WIESEL_TEST(HeavierImpactReportsLargerImpulse) {
  auto impulse_for_mass = [](float mass) {
    Scene scene;
    SetUpScene(scene);
    MakeFloor(scene);
    Entity box;
    RecordingBehavior* recorder =
        MakeFallingBoxWithBehavior(scene, box, 6.0f, mass);
    StepN(scene, 180);
    return recorder->last_impulse;
  };

  float light = impulse_for_mass(10.0f);
  float heavy = impulse_for_mass(200.0f);

  EXPECT_GT(light, 0.0f);
  EXPECT_GT(heavy, light * 2.0f);
}

// Stay fires while the pair remains in contact. This is the callback that was
// declared and documented but never dispatched at all.
WIESEL_TEST(CollisionStayFiresWhileResting) {
  Scene scene;
  SetUpScene(scene);
  MakeFloor(scene);

  Entity box;
  RecordingBehavior* recorder =
      MakeFallingBoxWithBehavior(scene, box, 2.0f, 10.0f);

  StepN(scene, 240);

  EXPECT_GT(recorder->stay_count, 10);
}

// Triggers dispatch on their own path and must not be reported as solid
// collisions, or a sensor volume would read as something to bounce off.
WIESEL_TEST(TriggerFiresTriggerCallbackNotCollision) {
  Scene scene;
  SetUpScene(scene);
  MakeFloor(scene, 0.0f, /*trigger=*/true);

  Entity box;
  RecordingBehavior* recorder =
      MakeFallingBoxWithBehavior(scene, box, 3.0f, 10.0f);

  StepN(scene, 180);

  EXPECT_GT(recorder->trigger_enter_count, 0);
  EXPECT_TRUE(recorder->enter_count == 0);
}

// A disabled behavior should hear nothing, which is what makes disabling a
// script a way to switch its logic off rather than merely stopping OnUpdate.
WIESEL_TEST(DisabledBehaviorReceivesNoCallbacks) {
  Scene scene;
  SetUpScene(scene);
  MakeFloor(scene);

  Entity box;
  RecordingBehavior* recorder =
      MakeFallingBoxWithBehavior(scene, box, 3.0f, 10.0f);
  recorder->SetEnabled(false);

  StepN(scene, 180);

  EXPECT_TRUE(recorder->enter_count == 0);
  EXPECT_TRUE(recorder->contact_count == 0);
}
