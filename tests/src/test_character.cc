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
// Character controller tests. The system is driven directly rather than
// through Scene::OnUpdate, for the same reason the physics tests are: a
// failure here should point at the controller, not at everything else a
// frame touches.
//

#include "physics/w_character_controller.h"
#include "systems/w_character_controller_system.h"
#include "w_test.h"
#include "w_test_scene.h"
#include "math/w_math.h"

using namespace wiesel;
using namespace wiesel::test;

namespace {

// A capsule with a controller attached.
Entity MakeCharacter(Scene& scene, const glm::vec3& position) {
  Entity entity = MakeCapsule(scene, position);
  entity.AddComponent<CharacterControllerComponent>();
  return entity;
}

// One frame: controller first, then the physics step, which is the order the
// real system priorities produce.
void Frame(Scene& scene, CharacterControllerSystem& system, int count = 1) {
  for (int i = 0; i < count; i++) {
    system.Update(scene, kStep);
    scene.GetPhysicsWorld().Update(kStep);
  }
}

}  // namespace

// The check that ground detection reaches past the character's own collider.
// A ray that stops inside the capsule finds nothing, because the cast ignores
// self, and the character would never register as standing on anything.
WIESEL_TEST(CharacterOnFloorIsGrounded) {
  Scene scene;
  SetUpScene(scene);
  MakeFloor(scene);
  Entity character = MakeCharacter(scene, {0.0f, kCapsuleRestHeight, 0.0f});
  scene.GetPhysicsWorld().EnsureBodiesExist();

  CharacterControllerSystem system;
  Frame(scene, system, 30);

  EXPECT_TRUE(character.GetComponent<CharacterControllerComponent>().grounded);
}

WIESEL_TEST(CharacterInAirIsNotGrounded) {
  Scene scene;
  SetUpScene(scene);
  MakeFloor(scene);
  Entity character = MakeCharacter(scene, {0.0f, 20.0f, 0.0f});
  scene.GetPhysicsWorld().EnsureBodiesExist();

  CharacterControllerSystem system;
  Frame(scene, system, 2);

  EXPECT_TRUE(!character.GetComponent<CharacterControllerComponent>().grounded);
}

// Walking should reach the requested speed and stop there, which is what
// makes MaxSpeed a usable tuning value rather than a suggestion.
WIESEL_TEST(CharacterWalksAtMaxSpeed) {
  Scene scene;
  SetUpScene(scene);
  MakeFloor(scene);
  Entity character = MakeCharacter(scene, {0.0f, kCapsuleRestHeight, 0.0f});
  scene.GetPhysicsWorld().EnsureBodiesExist();

  auto& cc = character.GetComponent<CharacterControllerComponent>();
  cc.max_speed = 4.0f;

  CharacterControllerSystem system;
  for (int i = 0; i < 120; i++) {
    character.GetComponent<CharacterControllerComponent>().move_input =
        {1.0f, 0.0f, 0.0f};
    Frame(scene, system);
  }

  glm::vec3 velocity =
      character.GetComponent<RigidBodyComponent>().GetLinearVelocity();
  EXPECT_NEAR(velocity.x, 4.0f, 0.35f);
}

// Input longer than unit length must not walk faster, or a diagonal stick
// would outrun a straight one.
WIESEL_TEST(OverlongInputIsClampedToMaxSpeed) {
  Scene scene;
  SetUpScene(scene);
  MakeFloor(scene);
  Entity character = MakeCharacter(scene, {0.0f, kCapsuleRestHeight, 0.0f});
  scene.GetPhysicsWorld().EnsureBodiesExist();

  character.GetComponent<CharacterControllerComponent>().max_speed = 4.0f;

  CharacterControllerSystem system;
  for (int i = 0; i < 120; i++) {
    // Length 10, which must be treated as length 1.
    character.GetComponent<CharacterControllerComponent>().move_input =
        {6.0f, 0.0f, 8.0f};
    Frame(scene, system);
  }

  glm::vec3 velocity =
      character.GetComponent<RigidBodyComponent>().GetLinearVelocity();
  float speed = std::sqrt(velocity.x * velocity.x + velocity.z * velocity.z);
  EXPECT_LT(speed, 4.5f);
}

WIESEL_TEST(GroundedCharacterCanJump) {
  Scene scene;
  SetUpScene(scene);
  MakeFloor(scene);
  Entity character = MakeCharacter(scene, {0.0f, kCapsuleRestHeight, 0.0f});
  scene.GetPhysicsWorld().EnsureBodiesExist();

  CharacterControllerSystem system;
  Frame(scene, system, 30);
  EXPECT_TRUE(character.GetComponent<CharacterControllerComponent>().grounded);

  character.GetComponent<CharacterControllerComponent>().jump_requested = true;
  Frame(scene, system);

  EXPECT_GT(character.GetComponent<RigidBodyComponent>().GetLinearVelocity().y,
            1.0f);
}

// A jump request while airborne must be dropped, not queued, or holding the
// key would fire again the instant the character lands.
WIESEL_TEST(AirborneJumpRequestIsDiscarded) {
  Scene scene;
  SetUpScene(scene);
  MakeFloor(scene);
  Entity character = MakeCharacter(scene, {0.0f, 10.0f, 0.0f});
  scene.GetPhysicsWorld().EnsureBodiesExist();

  CharacterControllerSystem system;
  character.GetComponent<CharacterControllerComponent>().jump_requested = true;
  Frame(scene, system);

  auto& cc = character.GetComponent<CharacterControllerComponent>();
  EXPECT_TRUE(!cc.jump_requested);
  // Still falling, not launched.
  EXPECT_LT(character.GetComponent<RigidBodyComponent>().GetLinearVelocity().y,
            0.0f);
}

// The spec's hard requirement: a character standing on something that moves
// should move with it. Here the platform is kinematic and driven by hand,
// standing in for the hauled object.
WIESEL_TEST(CharacterRidesAMovingPlatform) {
  Scene scene;
  SetUpScene(scene);

  Entity platform = scene.CreateEntity("platform");
  platform.GetComponent<TransformComponent>().SetPosition({0.0f, 0.0f, 0.0f});
  auto& platform_collider = platform.AddComponent<BoxColliderComponent>();
  platform_collider.half_extents = {5.0f, 0.5f, 5.0f};
  auto& platform_rb = platform.AddComponent<RigidBodyComponent>();
  platform_rb.type = RigidBodyType::Kinematic;

  Entity character = MakeCharacter(scene, {0.0f, kCapsuleRestHeight, 0.0f});
  scene.GetPhysicsWorld().EnsureBodiesExist();

  CharacterControllerSystem system;
  Frame(scene, system, 30);
  EXPECT_TRUE(character.GetComponent<CharacterControllerComponent>().grounded);

  float start_x = character.GetComponent<TransformComponent>().GetPosition().x;

  // Drive the platform sideways by moving its transform each frame, which is
  // how a kinematic body is meant to be moved.
  platform.GetComponent<RigidBodyComponent>().SetLinearVelocity(
      {2.0f, 0.0f, 0.0f});
  for (int i = 0; i < 60; i++) {
    auto& tc = platform.GetComponent<TransformComponent>();
    tc.SetPosition(tc.GetPosition() + glm::vec3(2.0f * kStep, 0.0f, 0.0f));
    Frame(scene, system);
  }

  float end_x = character.GetComponent<TransformComponent>().GetPosition().x;
  // The platform covered 2 m/s for one second. The character should have come
  // most of the way with it rather than being left behind.
  EXPECT_GT(end_x - start_x, 1.0f);
}

// The upright spring corrects a small tilt while the character is standing.
// This is what it is for: resisting the constant nudging a physics character
// gets from contacts, so it does not slowly keel over.
WIESEL_TEST(UprightSpringCorrectsASmallTilt) {
  Scene scene;
  SetUpScene(scene);
  MakeFloor(scene);
  Entity character = MakeCharacter(scene, {0.0f, kCapsuleRestHeight, 0.0f});
  character.GetComponent<TransformComponent>().SetRotation({12.0f, 0.0f, 0.0f});
  scene.GetPhysicsWorld().EnsureBodiesExist();

  CharacterControllerSystem system;
  Frame(scene, system, 180);

  // Measure the actual up axis rather than the euler angle, which wraps.
  glm::quat rotation = math::EulerToQuat(character.GetComponent<TransformComponent>().GetRotation());
  glm::vec3 up = rotation * glm::vec3(0.0f, 1.0f, 0.0f);
  // Started at 12 degrees, so up.y was about 0.978.
  EXPECT_GT(up.y, 0.99f);
}

// With the mass-scaled spring at its default, a character knocked flat gets
// back up. This is the behavior the defaults are chosen to give; a stiffness
// below the gravity floor described in the header would leave it down.
WIESEL_TEST(UprightSpringRightsAFallenCharacter) {
  Scene scene;
  SetUpScene(scene);
  MakeFloor(scene);
  Entity character = MakeCharacter(scene, {0.0f, kCapsuleRestHeight, 0.0f});
  character.GetComponent<TransformComponent>().SetRotation({88.0f, 0.0f, 0.0f});
  scene.GetPhysicsWorld().EnsureBodiesExist();

  CharacterControllerSystem system;
  Frame(scene, system, 240);

  glm::quat rotation = math::EulerToQuat(character.GetComponent<TransformComponent>().GetRotation());
  glm::vec3 up = rotation * glm::vec3(0.0f, 1.0f, 0.0f);
  EXPECT_GT(up.y, 0.9f);
}

// The torque scales with mass, so the spring alone rights a body at the same
// rate whatever it weighs. Tested in the air, with no floor: the moment a
// character is resting on something, contact friction enters and that part
// does not scale as cleanly, so this isolates the claim actually being made.
WIESEL_TEST(UprightSpringRateIsIndependentOfMassInFreeFall) {
  auto tilt_after_falling = [](float mass) {
    Scene scene;
    SetUpScene(scene);
    Entity character = MakeCharacter(scene, {0.0f, 200.0f, 0.0f});
    character.GetComponent<TransformComponent>().SetRotation(
        {60.0f, 0.0f, 0.0f});
    character.GetComponent<RigidBodyComponent>().mass = mass;
    scene.GetPhysicsWorld().EnsureBodiesExist();

    CharacterControllerSystem system;
    Frame(scene, system, 60);

    glm::quat rotation =
        math::EulerToQuat(character.GetComponent<TransformComponent>().GetRotation());
    return (rotation * glm::vec3(0.0f, 1.0f, 0.0f)).y;
  };

  float light = tilt_after_falling(70.0f);
  float heavy = tilt_after_falling(700.0f);

  // Both should have recovered, and by nearly the same amount.
  EXPECT_GT(light, 0.9f);
  EXPECT_NEAR(light, heavy, 0.02f);
}

// Physics makes no step at a time scale of 0, so whatever the controller added
// to a body in the meantime would hit it all at once afterwards.
WIESEL_TEST(CharacterGoesOnAfterAPauseAsIfThereWasNone) {
  auto rotation_after = [](int paused_frames) {
    Scene scene;
    SetUpScene(scene);
    Entity character = MakeCharacter(scene, {0.0f, 20.0f, 0.0f});
    character.GetComponent<TransformComponent>().SetRotation(
        {0.0f, 0.0f, 20.0f});
    character.GetComponent<CharacterControllerComponent>().upright_stiffness =
        50.0f;
    scene.GetPhysicsWorld().EnsureBodiesExist();

    CharacterControllerSystem system;
    Frame(scene, system, 5);
    for (int i = 0; i < paused_frames; i++) {
      system.Update(scene, 0.0f);
      scene.GetPhysicsWorld().Update(0.0f);
    }
    Frame(scene, system, 5);
    return character.GetComponent<TransformComponent>().GetRotation();
  };

  const glm::vec3 straight = rotation_after(0);
  const glm::vec3 paused = rotation_after(100);
  EXPECT_NEAR(paused.z, straight.z, 0.001f);
  EXPECT_NEAR(paused.x, straight.x, 0.001f);
}
