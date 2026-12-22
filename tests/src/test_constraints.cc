//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//
// A constraint names its target by entity id, so these cover both halves:
// that an id always means one entity, however the entity was made, and that
// a constraint with a target then holds the two bodies it should.

#include "physics/w_constraint.h"
#include "scene/w_prefab.h"
#include "scene/w_scene_serializer.h"
#include "ui/w_navigable.h"
#include "w_test.h"
#include "w_test_scene.h"

using namespace wiesel;
using namespace wiesel::test;

namespace {

glm::vec3 Position(Entity& entity) {
  return entity.GetComponent<TransformComponent>().GetPosition();
}

// What the editor's duplicate and paste do.
Entity Duplicate(Scene& scene, Entity entity) {
  return Prefab::DeserializeEntityTree(
      scene, Prefab::SerializeEntityTree(entity), EntityIds::Fresh);
}

// An Entity reads its links when it is made, so look them up again.
Entity Child(Entity& parent, size_t index) {
  Entity current{parent.handle(), parent.GetScene()};
  return Entity{(*current.child_handles())[index], parent.GetScene()};
}

// A parent holding two boxes, the first tied to the second. The shape of a
// prefab whose parts are constrained to each other.
Entity MakeLinkedPair(Scene& scene) {
  Entity root = scene.CreateEntity("pair");
  Entity first = MakeBox(scene, {0.0f, 5.0f, 0.0f});
  Entity second = MakeBox(scene, {3.0f, 5.0f, 0.0f});
  scene.LinkEntities(root.handle(), first.handle(), false);
  scene.LinkEntities(root.handle(), second.handle(), false);

  auto& constraint = first.AddComponent<ConstraintComponent>();
  constraint.type = ConstraintType::Distance;
  constraint.target = second.GetUUID();
  // A second kind of reference, resolved while loading instead of later.
  first.AddComponent<NavigableComponent>().nav_right = second.handle();
  return Entity{root.handle(), &scene};
}

}  // namespace

WIESEL_TEST(DuplicateGetsItsOwnId) {
  Scene scene;
  Entity original = MakeBox(scene, {0.0f, 5.0f, 0.0f});
  urkern::UUID original_id = original.GetUUID();
  Entity copy = Duplicate(scene, original);

  EXPECT_TRUE(!(copy.GetUUID() == original_id));
  // Looking the original up still finds the original.
  EXPECT_TRUE(scene.FindEntityByUUID(original_id) == original.handle());
  EXPECT_TRUE(scene.FindEntityByUUID(copy.GetUUID()) == copy.handle());

  // Removing the copy leaves the original findable.
  scene.RemoveEntity(copy.handle());
  scene.ProcessDestroyQueue();
  EXPECT_TRUE(scene.FindEntityByUUID(original_id) == original.handle());
}

// The case from the editor: duplicate a box, tie the copy to the original.
WIESEL_TEST(ConstraintBetweenAnEntityAndItsDuplicateHolds) {
  Scene scene;
  SetUpScene(scene);
  scene.GetPhysicsWorld().SetGravity({0.0f, 0.0f, 0.0f});
  Entity original = MakeBox(scene, {0.0f, 5.0f, 0.0f});
  Entity copy = Duplicate(scene, original);
  copy.GetComponent<TransformComponent>().SetPosition({3.0f, 5.0f, 0.0f});

  auto& constraint = copy.AddComponent<ConstraintComponent>();
  constraint.type = ConstraintType::Distance;
  constraint.target = original.GetUUID();
  constraint.min_distance = 0.0f;
  constraint.max_distance = 1.0f;
  StepN(scene, 120);

  // Three apart with a one unit leash: the two were pulled together.
  EXPECT_TRUE(constraint.constraint_ptr != nullptr);
  EXPECT_NEAR(glm::distance(Position(original), Position(copy)), 1.0f, 0.05f);
}

WIESEL_TEST(EachCopyOfATreeRefersToItsOwnEntities) {
  Scene scene;
  Entity original = MakeLinkedPair(scene);
  nlohmann::json tree = Prefab::SerializeEntityTree(original);
  nlohmann::json untouched = tree;

  Entity copies[2] = {
      Prefab::DeserializeEntityTree(scene, tree, EntityIds::Fresh),
      Prefab::DeserializeEntityTree(scene, tree, EntityIds::Fresh),
  };
  // The document is shared between instances, so it must not change.
  EXPECT_TRUE(tree == untouched);

  Entity trees[3] = {original, copies[0], copies[1]};
  for (Entity& root : trees) {
    Entity first = Child(root, 0);
    Entity second = Child(root, 1);
    EXPECT_TRUE(first.GetComponent<ConstraintComponent>().target ==
                second.GetUUID());
    EXPECT_TRUE(first.GetComponent<NavigableComponent>().nav_right ==
                second.handle());
  }
  EXPECT_TRUE(
      !(Child(copies[0], 1).GetUUID() == Child(copies[1], 1).GetUUID()));
  EXPECT_TRUE(!(Child(copies[0], 1).GetUUID() == Child(original, 1).GetUUID()));
}

// A door copied next to the first one still hangs on the same wall.
WIESEL_TEST(ReferencesOutOfTheTreeSurviveACopy) {
  Scene scene;
  Entity wall = MakeBox(scene, {0.0f, 5.0f, 0.0f});
  Entity door = MakeBox(scene, {3.0f, 5.0f, 0.0f});
  door.AddComponent<ConstraintComponent>().target = wall.GetUUID();

  Entity copy = Duplicate(scene, door);
  EXPECT_TRUE(copy.GetComponent<ConstraintComponent>().target ==
              wall.GetUUID());
}

// What undo does after a delete: the same entities come back.
WIESEL_TEST(KeepingIdsRestoresTheSameEntities) {
  Scene scene;
  Entity pair = MakeLinkedPair(scene);
  urkern::UUID first_id = Child(pair, 0).GetUUID();
  urkern::UUID second_id = Child(pair, 1).GetUUID();
  nlohmann::json tree = Prefab::SerializeEntityTree(pair);

  scene.RemoveEntity(pair.handle());
  scene.ProcessDestroyQueue();
  EXPECT_TRUE(scene.FindEntityByUUID(first_id) == entt::null);

  Entity restored = Prefab::DeserializeEntityTree(scene, tree, EntityIds::Keep);
  EXPECT_TRUE(Child(restored, 0).GetUUID() == first_id);
  EXPECT_TRUE(Child(restored, 1).GetUUID() == second_id);
  EXPECT_TRUE(Child(restored, 0).GetComponent<ConstraintComponent>().target ==
              second_id);
}

// Scenes saved while duplicating kept the id hold such pairs. Loading one
// must not leave two entities answering to one id.
WIESEL_TEST(SceneNeverHoldsTwoEntitiesUnderOneId) {
  Scene scene;
  Entity first = scene.CreateEntity("first");
  Entity second = scene.CreateEntityWithUUID(first.GetUUID(), "second");

  EXPECT_TRUE(!(second.GetUUID() == first.GetUUID()));
  EXPECT_TRUE(scene.FindEntityByUUID(first.GetUUID()) == first.handle());
  EXPECT_TRUE(scene.FindEntityByUUID(second.GetUUID()) == second.handle());
}

WIESEL_TEST(ConstraintOnItselfStaysPending) {
  Scene scene;
  SetUpScene(scene);
  Entity box = MakeBox(scene, {0.0f, 5.0f, 0.0f});
  auto& constraint = box.AddComponent<ConstraintComponent>();
  constraint.target = box.GetUUID();
  StepN(scene, 10);
  EXPECT_TRUE(constraint.constraint_ptr == nullptr);
}

WIESEL_TEST(AnchorConversionRoundTrips) {
  TransformComponent transform;
  transform.SetPosition({1.0f, 2.0f, 3.0f});
  transform.SetRotation({20.0f, 45.0f, -30.0f});
  transform.SetScale({2.0f, 0.5f, 4.0f});

  glm::vec3 anchor{0.5f, -0.25f, 1.0f};
  glm::vec3 world = ConstraintAnchorToWorld(transform, anchor);
  glm::vec3 back = ConstraintAnchorToLocal(transform, world);
  EXPECT_NEAR(glm::distance(anchor, back), 0.0f, 1e-4f);
}

// With the anchors brought together, a constraint of any type starts at rest.
// Left apart, every type but Distance drags the two bodies into each other.
WIESEL_TEST(MetAnchorsLeaveTheBodiesWhereTheyAre) {
  const ConstraintType types[] = {ConstraintType::Fixed, ConstraintType::Point,
                                  ConstraintType::Hinge,
                                  ConstraintType::Slider};
  for (ConstraintType type : types) {
    Scene scene;
    SetUpScene(scene);
    scene.GetPhysicsWorld().SetGravity({0.0f, 0.0f, 0.0f});
    Entity a = MakeBox(scene, {0.0f, 5.0f, 0.0f});
    Entity b = MakeBox(scene, {3.0f, 5.0f, 0.0f});
    auto& constraint = a.AddComponent<ConstraintComponent>();
    constraint.type = type;
    constraint.target = b.GetUUID();
    constraint.MeetAnchors(a.GetComponent<TransformComponent>(),
                           &b.GetComponent<TransformComponent>());
    StepN(scene, 120);

    EXPECT_TRUE(constraint.constraint_ptr != nullptr);
    EXPECT_NEAR(glm::distance(Position(a), {0.0f, 5.0f, 0.0f}), 0.0f, 0.01f);
    EXPECT_NEAR(glm::distance(Position(b), {3.0f, 5.0f, 0.0f}), 0.0f, 0.01f);
  }
}

// A weld to a target carries the body: without it the box would fall.
WIESEL_TEST(FixedConstraintHangsABodyOnItsTarget) {
  Scene scene;
  SetUpScene(scene);
  Entity holder = MakeBox(scene, {3.0f, 5.0f, 0.0f});
  holder.GetComponent<RigidBodyComponent>().type = RigidBodyType::Kinematic;
  Entity box = MakeBox(scene, {0.0f, 5.0f, 0.0f});

  auto& constraint = box.AddComponent<ConstraintComponent>();
  constraint.type = ConstraintType::Fixed;
  constraint.target = holder.GetUUID();
  constraint.MeetAnchors(box.GetComponent<TransformComponent>(),
                         &holder.GetComponent<TransformComponent>());
  StepN(scene, 120);

  EXPECT_NEAR(glm::distance(Position(box), {0.0f, 5.0f, 0.0f}), 0.0f, 0.05f);
}

// Against the world, anchor B is a world position.
WIESEL_TEST(MeetingAnchorsWithoutATargetPinsTheBodyInPlace) {
  Scene scene;
  SetUpScene(scene);
  Entity box = MakeBox(scene, {2.0f, 5.0f, -1.0f});
  auto& constraint = box.AddComponent<ConstraintComponent>();
  constraint.type = ConstraintType::Point;
  constraint.MeetAnchors(box.GetComponent<TransformComponent>(), nullptr);
  StepN(scene, 120);

  EXPECT_NEAR(glm::distance(Position(box), {2.0f, 5.0f, -1.0f}), 0.0f, 0.05f);
}

// The order the inspector goes through: a new constraint, switched to
// Distance, then given a target. Anchor B was a world position until the
// target arrived and must not be read as a point on the target afterwards.
WIESEL_TEST(DistanceConstraintGainsItsTargetAtTheOrigin) {
  Scene scene;
  SetUpScene(scene);
  scene.GetPhysicsWorld().SetGravity({0.0f, 0.0f, 0.0f});
  Entity a = MakeBox(scene, {0.0f, 5.0f, 0.0f});
  Entity b = MakeBox(scene, {3.0f, 5.0f, 0.0f});
  auto& own = a.GetComponent<TransformComponent>();

  auto& constraint = a.AddComponent<ConstraintComponent>();
  constraint.ResetAnchorB(own, nullptr);
  // Pinned to the world where it stands.
  EXPECT_NEAR(glm::distance(constraint.anchor_b, {0.0f, 5.0f, 0.0f}), 0.0f,
              1e-5f);

  constraint.type = ConstraintType::Distance;
  constraint.ResetAnchorB(own, nullptr);
  constraint.target = b.GetUUID();
  constraint.ResetAnchorB(own, &b.GetComponent<TransformComponent>());
  EXPECT_NEAR(glm::length(constraint.anchor_b), 0.0f, 1e-6f);

  // It spans the gap the two started with instead of closing it.
  StepN(scene, 120);
  EXPECT_NEAR(glm::distance(Position(a), Position(b)), 3.0f, 0.01f);

  // Switched to a type that needs them together, the anchors meet again.
  constraint.type = ConstraintType::Point;
  constraint.ResetAnchorB(own, &b.GetComponent<TransformComponent>());
  EXPECT_NEAR(glm::distance(constraint.anchor_b, {-3.0f, 0.0f, 0.0f}), 0.0f,
              1e-4f);
}

// What the editor does to leave play mode: remove everything, then load the
// snapshot into the same scene. The ids have to be free again by then, or
// every entity would come back under a new one and no reference would resolve.
WIESEL_TEST(ReloadingAClearedSceneBringsTheSameIdsBack) {
  Scene scene;
  Entity pair = MakeLinkedPair(scene);
  urkern::UUID root_id = pair.GetUUID();
  urkern::UUID first_id = Child(pair, 0).GetUUID();
  urkern::UUID second_id = Child(pair, 1).GetUUID();
  std::string snapshot = scene_serializer::SerializeToString(scene);

  std::vector<entt::entity> all(scene.GetSceneHierarchy());
  for (entt::entity handle : all) {
    scene.RemoveEntity(handle);
  }
  scene.ProcessDestroyQueue();
  EXPECT_TRUE(scene_serializer::DeserializeFromString(scene, snapshot));

  entt::entity first = scene.FindEntityByUUID(first_id);
  EXPECT_TRUE(scene.FindEntityByUUID(root_id) != entt::null);
  EXPECT_TRUE(first != entt::null);
  EXPECT_TRUE(scene.FindEntityByUUID(second_id) != entt::null);
  if (first != entt::null) {
    EXPECT_TRUE(scene.GetComponent<ConstraintComponent>(first).target ==
                second_id);
  }
}
