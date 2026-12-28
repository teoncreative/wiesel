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
// A first-person camera is a child entity, so whether a child's world matrix
// catches up in the same pass its parent moved decides whether the view
// renders where the player is or where the player was. One frame of lag on a
// camera reads as the whole world sliding when you walk.
//
// TransformSystem is driven directly rather than through Scene::OnUpdate,
// which would pull in systems that need a renderer.
//

#include "math/w_math.h"
#include "scene/w_components.h"
#include "scene/w_entity.h"
#include "scene/w_scene.h"
#include "scene/w_scene_serializer.h"
#include "systems/w_transform_system.h"
#include "w_test.h"

using namespace wiesel;
using namespace wiesel::test;

WIESEL_TEST(ChildWorldTransformFollowsParentSameFrame) {
  Scene scene;
  TransformSystem transforms;

  Entity parent = scene.CreateEntity("parent");
  Entity child = scene.CreateEntity("child");
  scene.LinkEntities(parent.handle(), child.handle());
  child.GetComponent<TransformComponent>().SetPosition({0.0f, 2.0f, 0.0f});

  transforms.Update(scene, 1.0f / 60.0f);

  parent.GetComponent<TransformComponent>().SetPosition({10.0f, 0.0f, 0.0f});
  transforms.Update(scene, 1.0f / 60.0f);

  glm::vec3 world = child.GetComponent<TransformComponent>().GetWorldPosition();
  EXPECT_NEAR(world.x, 10.0f, 0.001f);
  EXPECT_NEAR(world.y, 2.0f, 0.001f);
}

// The same the other way round: a child moving must not need its parent to
// move as well before it takes effect.
WIESEL_TEST(ChildOwnMoveAppliesSameFrame) {
  Scene scene;
  TransformSystem transforms;

  Entity parent = scene.CreateEntity("parent");
  Entity child = scene.CreateEntity("child");
  scene.LinkEntities(parent.handle(), child.handle());
  parent.GetComponent<TransformComponent>().SetPosition({5.0f, 0.0f, 0.0f});
  transforms.Update(scene, 1.0f / 60.0f);

  child.GetComponent<TransformComponent>().SetPosition({0.0f, 3.0f, 0.0f});
  transforms.Update(scene, 1.0f / 60.0f);

  glm::vec3 world = child.GetComponent<TransformComponent>().GetWorldPosition();
  EXPECT_NEAR(world.x, 5.0f, 0.001f);
  EXPECT_NEAR(world.y, 3.0f, 0.001f);
}

// Removal is queued, and a parent takes its children with it.
WIESEL_TEST(RemovingParentRemovesItsChildren) {
  Scene scene;
  Entity parent = scene.CreateEntity("parent");
  Entity child = scene.CreateEntity("child");
  Entity grandchild = scene.CreateEntity("grandchild");
  scene.LinkEntities(parent.handle(), child.handle());
  scene.LinkEntities(child.handle(), grandchild.handle());

  scene.RemoveEntity(parent.handle());
  EXPECT_TRUE(scene.IsValid(grandchild.handle()));

  scene.ProcessDestroyQueue();
  EXPECT_TRUE(!scene.IsValid(parent.handle()));
  EXPECT_TRUE(!scene.IsValid(child.handle()));
  EXPECT_TRUE(!scene.IsValid(grandchild.handle()));
  EXPECT_TRUE(scene.GetSceneHierarchy().empty());
}

namespace {

int g_dangling_children = 0;

void CountDanglingChildren(entt::registry& registry, entt::entity entity) {
  for (entt::entity child : registry.get<TreeComponent>(entity).children) {
    if (!registry.valid(child)) {
      g_dangling_children++;
    }
  }
}

}  // namespace

// Whatever runs while a parent is destroyed may walk its children, so a
// child destroyed just before it must be off the list by then.
WIESEL_TEST(RemovedParentNeverListsDestroyedChildren) {
  Scene scene;
  Entity parent = scene.CreateEntity("parent");
  Entity child = scene.CreateEntity("child");
  scene.LinkEntities(parent.handle(), child.handle());
  g_dangling_children = 0;
  scene.GetRegistry()
      .on_destroy<TreeComponent>()
      .connect<&CountDanglingChildren>();

  // Child first, so it is destroyed before its parent.
  scene.RemoveEntity(child.handle());
  scene.RemoveEntity(parent.handle());
  scene.ProcessDestroyQueue();

  EXPECT_TRUE(!scene.IsValid(parent.handle()));
  EXPECT_TRUE(!scene.IsValid(child.handle()));
  EXPECT_TRUE(g_dangling_children == 0);
}

WIESEL_TEST(RemovingAnEntityTwiceIsHarmless) {
  Scene scene;
  Entity keep = scene.CreateEntity("keep");
  Entity gone = scene.CreateEntity("gone");

  scene.RemoveEntity(gone.handle());
  scene.RemoveEntity(gone.handle());
  scene.ProcessDestroyQueue();

  EXPECT_TRUE(scene.IsValid(keep.handle()));
  EXPECT_TRUE(!scene.IsValid(gone.handle()));

  // The queue is empty again, so a later removal still goes through.
  scene.RemoveEntity(keep.handle());
  scene.ProcessDestroyQueue();
  EXPECT_TRUE(!scene.IsValid(keep.handle()));
}

// A parent that stays loses exactly the children that were removed.
WIESEL_TEST(SurvivingParentKeepsItsOtherChildren) {
  Scene scene;
  Entity parent = scene.CreateEntity("parent");
  std::vector<Entity> children;
  for (int i = 0; i < 200; i++) {
    Entity child = scene.CreateEntity("child");
    scene.LinkEntities(parent.handle(), child.handle());
    children.push_back(child);
  }

  for (size_t i = 0; i < children.size(); i++) {
    if (i % 2 == 0) {
      scene.RemoveEntity(children[i].handle());
    }
  }
  scene.ProcessDestroyQueue();

  const auto& remaining = parent.GetComponent<TreeComponent>().children;
  EXPECT_TRUE(remaining.size() == 100);
  for (size_t i = 0; i < children.size(); i++) {
    bool listed = std::find(remaining.begin(), remaining.end(),
                            children[i].handle()) != remaining.end();
    EXPECT_TRUE(listed == (i % 2 == 1));
    EXPECT_TRUE(scene.IsValid(children[i].handle()) == (i % 2 == 1));
  }
  EXPECT_TRUE(scene.GetSceneHierarchy().size() == 101);
}

namespace {

// Names of the scene's roots, top to bottom as the hierarchy panel lists them.
std::string Roots(Scene& scene) {
  std::string names;
  for (entt::entity handle : scene.GetSceneHierarchy()) {
    Entity entity{handle, &scene};
    if (!entity.GetParent()) {
      names += entity.GetName();
    }
  }
  return names;
}

std::string Children(Scene& scene, Entity& parent) {
  std::string names;
  Entity current{parent.handle(), &scene};
  if (current.child_handles()) {
    for (entt::entity handle : *current.child_handles()) {
      names += Entity{handle, &scene}.GetName();
    }
  }
  return names;
}

}  // namespace

WIESEL_TEST(PlacingReordersRoots) {
  Scene scene;
  Entity a = scene.CreateEntity("a");
  Entity b = scene.CreateEntity("b");
  Entity c = scene.CreateEntity("c");
  EXPECT_TRUE(Roots(scene) == "abc");

  EXPECT_TRUE(
      scene.PlaceEntity(c.handle(), a.handle(), EntityPlacement::Before));
  EXPECT_TRUE(Roots(scene) == "cab");
  EXPECT_TRUE(
      scene.PlaceEntity(c.handle(), a.handle(), EntityPlacement::After));
  EXPECT_TRUE(Roots(scene) == "acb");
  EXPECT_TRUE(
      scene.PlaceEntity(a.handle(), b.handle(), EntityPlacement::After));
  EXPECT_TRUE(Roots(scene) == "cba");
}

// Dropping a child at the edge of a root row is the way out of its parent.
WIESEL_TEST(PlacingNextToARootUnparents) {
  Scene scene;
  Entity a = scene.CreateEntity("a");
  Entity parent = scene.CreateEntity("p");
  Entity x = scene.CreateEntity("x");
  Entity y = scene.CreateEntity("y");
  Entity b = scene.CreateEntity("b");
  scene.LinkEntities(parent.handle(), x.handle());
  scene.LinkEntities(parent.handle(), y.handle());
  EXPECT_TRUE(Roots(scene) == "apb");

  EXPECT_TRUE(
      scene.PlaceEntity(y.handle(), a.handle(), EntityPlacement::After));
  EXPECT_TRUE(Roots(scene) == "aypb");
  EXPECT_TRUE(Children(scene, parent) == "x");
  EXPECT_TRUE(!Entity(y.handle(), &scene).GetParent());
}

WIESEL_TEST(PlacingOrdersChildren) {
  Scene scene;
  Entity parent = scene.CreateEntity("p");
  Entity x = scene.CreateEntity("x");
  Entity y = scene.CreateEntity("y");
  Entity z = scene.CreateEntity("z");
  Entity root = scene.CreateEntity("r");
  scene.LinkEntities(parent.handle(), x.handle());
  scene.LinkEntities(parent.handle(), y.handle());
  scene.LinkEntities(parent.handle(), z.handle());

  // Within one parent.
  EXPECT_TRUE(
      scene.PlaceEntity(z.handle(), x.handle(), EntityPlacement::Before));
  EXPECT_TRUE(Children(scene, parent) == "zxy");

  // From the root level, between two children.
  EXPECT_TRUE(
      scene.PlaceEntity(root.handle(), x.handle(), EntityPlacement::After));
  EXPECT_TRUE(Children(scene, parent) == "zxry");
  EXPECT_TRUE(Roots(scene) == "p");

  EXPECT_TRUE(scene.PlaceEntity(y.handle(), parent.handle(),
                                EntityPlacement::FirstChild));
  EXPECT_TRUE(Children(scene, parent) == "yzxr");
  EXPECT_TRUE(scene.PlaceEntity(y.handle(), parent.handle(),
                                EntityPlacement::LastChild));
  EXPECT_TRUE(Children(scene, parent) == "zxry");
}

WIESEL_TEST(PlacingAnEntityInsideItselfIsRefused) {
  Scene scene;
  Entity parent = scene.CreateEntity("p");
  Entity child = scene.CreateEntity("c");
  Entity grandchild = scene.CreateEntity("g");
  scene.LinkEntities(parent.handle(), child.handle());
  scene.LinkEntities(child.handle(), grandchild.handle());

  EXPECT_TRUE(!scene.PlaceEntity(parent.handle(), grandchild.handle(),
                                 EntityPlacement::Before));
  EXPECT_TRUE(!scene.PlaceEntity(parent.handle(), child.handle(),
                                 EntityPlacement::LastChild));
  EXPECT_TRUE(!scene.PlaceEntity(parent.handle(), parent.handle(),
                                 EntityPlacement::After));
  EXPECT_TRUE(Roots(scene) == "p");
  EXPECT_TRUE(Children(scene, parent) == "c");
  EXPECT_TRUE(Children(scene, child) == "g");
}

// The order is what a saved scene lists its entities in.
WIESEL_TEST(PlacedOrderSurvivesSaving) {
  Scene scene;
  Entity a = scene.CreateEntity("a");
  Entity b = scene.CreateEntity("b");
  Entity c = scene.CreateEntity("c");
  Entity d = scene.CreateEntity("d");
  scene.PlaceEntity(c.handle(), a.handle(), EntityPlacement::Before);
  scene.PlaceEntity(d.handle(), b.handle(), EntityPlacement::LastChild);
  scene.PlaceEntity(a.handle(), b.handle(), EntityPlacement::FirstChild);

  Scene loaded;
  EXPECT_TRUE(scene_serializer::DeserializeFromString(
      loaded, scene_serializer::SerializeToString(scene)));
  EXPECT_TRUE(Roots(loaded) == "cb");
  Entity loaded_b{loaded.FindEntityByUUID(b.GetUUID()), &loaded};
  EXPECT_TRUE(Children(loaded, loaded_b) == "ad");
}

WIESEL_TEST(EntityPlaceNamesTheNeighbors) {
  Scene scene;
  Entity a = scene.CreateEntity("a");
  Entity parent = scene.CreateEntity("p");
  Entity x = scene.CreateEntity("x");
  Entity y = scene.CreateEntity("y");
  Entity z = scene.CreateEntity("z");
  Entity c = scene.CreateEntity("c");
  scene.LinkEntities(parent.handle(), x.handle());
  scene.LinkEntities(parent.handle(), y.handle());
  scene.LinkEntities(parent.handle(), z.handle());

  // Among roots the children in between do not count.
  EntityPlace of_parent = scene.GetEntityPlace(parent.handle());
  EXPECT_TRUE(of_parent.parent == entt::null);
  EXPECT_TRUE(of_parent.previous == a.handle());
  EXPECT_TRUE(of_parent.next == c.handle());
  EXPECT_TRUE(scene.GetEntityPlace(a.handle()).previous == entt::null);
  EXPECT_TRUE(scene.GetEntityPlace(c.handle()).next == entt::null);

  EntityPlace of_y = scene.GetEntityPlace(y.handle());
  EXPECT_TRUE(of_y.parent == parent.handle());
  EXPECT_TRUE(of_y.previous == x.handle());
  EXPECT_TRUE(of_y.next == z.handle());
}

// What undo relies on: wherever an entity is moved to, the place taken before
// the move puts it back.
WIESEL_TEST(PlacingBackUndoesAnyMove) {
  Scene scene;
  Entity a = scene.CreateEntity("a");
  Entity parent = scene.CreateEntity("p");
  Entity x = scene.CreateEntity("x");
  Entity y = scene.CreateEntity("y");
  Entity z = scene.CreateEntity("z");
  Entity only = scene.CreateEntity("o");
  Entity c = scene.CreateEntity("c");
  scene.LinkEntities(parent.handle(), x.handle());
  scene.LinkEntities(parent.handle(), y.handle());
  scene.LinkEntities(parent.handle(), z.handle());
  scene.LinkEntities(c.handle(), only.handle());

  struct Move {
    entt::entity entity;
    entt::entity anchor;
    EntityPlacement placement;
  };

  const Move moves[] = {
      // A root in the middle goes under a parent.
      {parent.handle(), c.handle(), EntityPlacement::LastChild},
      // A middle child leaves for the root level.
      {y.handle(), a.handle(), EntityPlacement::Before},
      // First and last children trade ends.
      {x.handle(), parent.handle(), EntityPlacement::LastChild},
      {z.handle(), parent.handle(), EntityPlacement::FirstChild},
      // First and last roots trade ends.
      {a.handle(), c.handle(), EntityPlacement::After},
      {c.handle(), a.handle(), EntityPlacement::Before},
      // An only child leaves, so only its parent is left to name its place.
      {only.handle(), a.handle(), EntityPlacement::After},
      // To another parent.
      {only.handle(), x.handle(), EntityPlacement::After},
  };

  auto shape = [&] {
    return Roots(scene) + "|" + Children(scene, parent) + "|" +
           Children(scene, c);
  };
  const std::string original = shape();
  EXPECT_TRUE(original == "apc|xyz|o");

  for (const Move& move : moves) {
    EntityPlace before = scene.GetEntityPlace(move.entity);
    EXPECT_TRUE(scene.PlaceEntity(move.entity, move.anchor, move.placement));
    EXPECT_TRUE(shape() != original);
    EXPECT_TRUE(scene.PlaceEntity(move.entity, before));
    EXPECT_TRUE(shape() == original);
  }
}

// With nothing beside it and nothing above it, there is nothing to name.
WIESEL_TEST(PlacingBackTheOnlyRootUnparentsIt) {
  Scene scene;
  Entity root = scene.CreateEntity("r");
  Entity child = scene.CreateEntity("c");
  scene.LinkEntities(root.handle(), child.handle());

  // The child becomes a second root, then the first one moves under it.
  EntityPlace before = scene.GetEntityPlace(root.handle());
  EXPECT_TRUE(before == EntityPlace{});
  scene.PlaceEntity(child.handle(), root.handle(), EntityPlacement::After);
  scene.PlaceEntity(root.handle(), child.handle(), EntityPlacement::LastChild);
  EXPECT_TRUE(Roots(scene) == "c");

  EXPECT_TRUE(scene.PlaceEntity(root.handle(), before));
  EXPECT_TRUE(!Entity(root.handle(), &scene).GetParent());
}

// --- Reparenting keeps an entity where it is ---
//
// None of these run the transform system: a link has to work from the
// transforms as they are, not from matrices cached by the last update.

namespace {

void Place(Entity entity, const glm::vec3& position, const glm::vec3& rotation,
           const glm::vec3& scale = glm::vec3(1.0f)) {
  auto& transform = entity.GetComponent<TransformComponent>();
  transform.SetPosition(position);
  transform.SetRotation(rotation);
  transform.SetScale(scale);
}

void ExpectSameMatrix(const glm::mat4& a, const glm::mat4& b,
                      float tolerance = 1e-3f) {
  for (int column = 0; column < 4; column++) {
    for (int row = 0; row < 4; row++) {
      EXPECT_NEAR(a[column][row], b[column][row], tolerance);
    }
  }
}

// A parent chain that is moved, turned and evenly scaled at two levels.
struct Rig {
  Rig() {
    grandparent = scene.CreateEntity("grandparent");
    Place(grandparent, {5, 1, -3}, {0, 90, 0}, glm::vec3(2.0f));
    parent = scene.CreateEntity("parent");
    Place(parent, {1, 2, 3}, {20, 45, 70}, glm::vec3(0.5f));
    scene.LinkEntities(grandparent.handle(), parent.handle(), false);
    other = scene.CreateEntity("other");
    Place(other, {-4, 0, 9}, {-30, 10, 5}, glm::vec3(3.0f));
    child = scene.CreateEntity("child");
    Place(child, {7, -2, 4}, {10, 200, -35}, {1.0f, 2.0f, 0.5f});
  }

  Scene scene;
  Entity grandparent{entt::null, nullptr};
  Entity parent{entt::null, nullptr};
  Entity other{entt::null, nullptr};
  Entity child{entt::null, nullptr};
};

}  // namespace

WIESEL_TEST(WorldMatrixIsBuiltFromTheTransformsAsTheyAre) {
  Rig rig;
  // By hand: grandparent, then parent.
  glm::mat4 expected =
      rig.grandparent.GetComponent<TransformComponent>().GetLocalMatrix() *
      rig.parent.GetComponent<TransformComponent>().GetLocalMatrix();
  ExpectSameMatrix(rig.scene.GetWorldMatrix(rig.parent.handle()), expected);
  // The cached matrix has not been updated and is still the identity.
  ExpectSameMatrix(
      rig.parent.GetComponent<TransformComponent>().GetTransformMatrix(),
      glm::mat4(1.0f));
}

WIESEL_TEST(LinkingKeepsTheChildWhereItIs) {
  Rig rig;
  glm::mat4 before = rig.scene.GetWorldMatrix(rig.child.handle());
  rig.scene.LinkEntities(rig.parent.handle(), rig.child.handle());
  ExpectSameMatrix(rig.scene.GetWorldMatrix(rig.child.handle()), before);
  // It did get a new local transform for that.
  EXPECT_TRUE(
      glm::distance(rig.child.GetComponent<TransformComponent>().GetPosition(),
                    glm::vec3(7, -2, 4)) > 0.5f);
  EXPECT_TRUE(rig.child.GetComponent<TransformComponent>().IsChanged());
}

WIESEL_TEST(MovingBetweenParentsKeepsTheChildWhereItIs) {
  Rig rig;
  rig.scene.LinkEntities(rig.parent.handle(), rig.child.handle());
  glm::mat4 before = rig.scene.GetWorldMatrix(rig.child.handle());

  rig.scene.LinkEntities(rig.other.handle(), rig.child.handle());
  ExpectSameMatrix(rig.scene.GetWorldMatrix(rig.child.handle()), before);
  // It left the old parent's list and is in the new one's.
  EXPECT_TRUE(rig.scene.GetComponent<TreeComponent>(rig.parent.handle())
                  .children.empty());
  EXPECT_TRUE(rig.scene.GetComponent<TreeComponent>(rig.other.handle())
                  .children.size() == 1);

  rig.scene.LinkEntities(rig.grandparent.handle(), rig.child.handle());
  ExpectSameMatrix(rig.scene.GetWorldMatrix(rig.child.handle()), before);
}

WIESEL_TEST(UnlinkingKeepsTheChildWhereItIs) {
  Rig rig;
  rig.scene.LinkEntities(rig.parent.handle(), rig.child.handle());
  glm::mat4 before = rig.scene.GetWorldMatrix(rig.child.handle());

  rig.scene.UnlinkEntities(rig.parent.handle(), rig.child.handle());
  ExpectSameMatrix(rig.scene.GetWorldMatrix(rig.child.handle()), before);
  // Without a parent its local transform is its world transform.
  ExpectSameMatrix(
      rig.child.GetComponent<TransformComponent>().GetLocalMatrix(), before);
}

// Placing in the hierarchy, as the editor's drag does, goes the same way.
WIESEL_TEST(PlacingUnderAndOutOfAParentKeepsTheEntityWhereItIs) {
  Rig rig;
  glm::mat4 before = rig.scene.GetWorldMatrix(rig.child.handle());
  EXPECT_TRUE(rig.scene.PlaceEntity(rig.child.handle(), rig.parent.handle(),
                                    EntityPlacement::LastChild));
  ExpectSameMatrix(rig.scene.GetWorldMatrix(rig.child.handle()), before);
  EXPECT_TRUE(rig.scene.PlaceEntity(rig.child.handle(), rig.other.handle(),
                                    EntityPlacement::After));
  ExpectSameMatrix(rig.scene.GetWorldMatrix(rig.child.handle()), before);
}

WIESEL_TEST(LinkingAPivotedEntityKeepsItWhereItIs) {
  Rig rig;
  rig.child.GetComponent<TransformComponent>().SetPivot({0.5f, -1.0f, 2.0f});
  rig.parent.GetComponent<TransformComponent>().SetPivot({3.0f, 0.0f, 1.0f});
  glm::mat4 before = rig.scene.GetWorldMatrix(rig.child.handle());

  rig.scene.LinkEntities(rig.parent.handle(), rig.child.handle());
  ExpectSameMatrix(rig.scene.GetWorldMatrix(rig.child.handle()), before);
  EXPECT_NEAR(rig.child.GetComponent<TransformComponent>().GetPivot().y, -1.0f,
              1e-6f);
  rig.scene.UnlinkEntities(rig.parent.handle(), rig.child.handle());
  ExpectSameMatrix(rig.scene.GetWorldMatrix(rig.child.handle()), before);
}

WIESEL_TEST(LinkingAMirroredEntityKeepsItMirrored) {
  Rig rig;
  Place(rig.child, {7, -2, 4}, {10, 200, -35}, {-1.0f, 2.0f, 0.5f});
  glm::mat4 before = rig.scene.GetWorldMatrix(rig.child.handle());
  rig.scene.LinkEntities(rig.parent.handle(), rig.child.handle());
  ExpectSameMatrix(rig.scene.GetWorldMatrix(rig.child.handle()), before);
  EXPECT_TRUE(glm::determinant(glm::mat3(
                  rig.scene.GetWorldMatrix(rig.child.handle()))) < 0.0f);
}

// With local values already relative to the parent, as when a scene loads,
// a link must leave them alone, whatever parent the child had before.
WIESEL_TEST(LinkingWithoutConversionKeepsTheLocalValues) {
  Rig rig;
  rig.scene.LinkEntities(rig.parent.handle(), rig.child.handle());
  Place(rig.child, {1, 2, 3}, {270, 0, 0}, {1.0f, 2.0f, 3.0f});
  rig.child.GetComponent<TransformComponent>().ClearChanged();

  rig.scene.LinkEntities(rig.other.handle(), rig.child.handle(), false);
  const auto& transform = rig.child.GetComponent<TransformComponent>();
  EXPECT_TRUE(transform.GetPosition() == glm::vec3(1, 2, 3));
  EXPECT_TRUE(transform.GetRotation() == glm::vec3(270, 0, 0));
  EXPECT_TRUE(transform.GetScale() == glm::vec3(1, 2, 3));
  // Its world matrix moved with the parent, so it has to be rebuilt.
  EXPECT_TRUE(transform.IsChanged());
}

// Under a parent that is only moved, nothing but the position needs to
// change, and angles must not come back rewritten.
WIESEL_TEST(MovedOnlyParentChangesThePositionOnly) {
  Scene scene;
  Entity parent = scene.CreateEntity("parent");
  Place(parent, {10, 0, -5}, {0, 0, 0});
  Entity child = scene.CreateEntity("child");
  Place(child, {12, 3, 1}, {270, 450, -190}, {1.5f, 1.0f, 0.25f});

  scene.LinkEntities(parent.handle(), child.handle());
  const auto& transform = child.GetComponent<TransformComponent>();
  EXPECT_NEAR(transform.GetPosition().x, 2.0f, 1e-5f);
  EXPECT_NEAR(transform.GetPosition().y, 3.0f, 1e-5f);
  EXPECT_NEAR(transform.GetPosition().z, 6.0f, 1e-5f);
  EXPECT_TRUE(transform.GetRotation() == glm::vec3(270, 450, -190));
  EXPECT_TRUE(transform.GetScale() == glm::vec3(1.5f, 1.0f, 0.25f));

  scene.UnlinkEntities(parent.handle(), child.handle());
  EXPECT_NEAR(transform.GetPosition().x, 12.0f, 1e-5f);
  EXPECT_TRUE(transform.GetRotation() == glm::vec3(270, 450, -190));
  EXPECT_TRUE(transform.GetScale() == glm::vec3(1.5f, 1.0f, 0.25f));
}

// A parent that is turned and scaled unevenly shears a child that is turned
// against it. Position, rotation and scale cannot hold a shear, so the child
// cannot stay exactly where it was. It must still end up somewhere sane.
WIESEL_TEST(ShearingParentStillGivesAFiniteTransform) {
  Scene scene;
  Entity parent = scene.CreateEntity("parent");
  Place(parent, {1, 2, 3}, {0, 30, 0}, {4.0f, 1.0f, 1.0f});
  Entity child = scene.CreateEntity("child");
  Place(child, {5, 0, 0}, {0, 0, 45});
  glm::mat4 before = scene.GetWorldMatrix(child.handle());

  scene.LinkEntities(parent.handle(), child.handle());
  glm::mat4 after = scene.GetWorldMatrix(child.handle());
  for (int column = 0; column < 4; column++) {
    for (int row = 0; row < 4; row++) {
      EXPECT_TRUE(std::isfinite(after[column][row]));
    }
  }
  // Its place is kept even where its shape cannot be.
  EXPECT_NEAR(after[3].x, before[3].x, 1e-3f);
  EXPECT_NEAR(after[3].y, before[3].y, 1e-3f);
  EXPECT_NEAR(after[3].z, before[3].z, 1e-3f);
}

// The transform system and a link read the same matrices.
WIESEL_TEST(TransformSystemAgreesWithTheSceneOnWorldMatrices) {
  Rig rig;
  rig.scene.LinkEntities(rig.parent.handle(), rig.child.handle());
  TransformSystem transforms;
  transforms.Update(rig.scene, 0.016f);
  ExpectSameMatrix(
      rig.child.GetComponent<TransformComponent>().GetTransformMatrix(),
      rig.scene.GetWorldMatrix(rig.child.handle()), 1e-5f);
}

WIESEL_TEST(LocalMatrixRoundTripsThroughPositionRotationAndScale) {
  TransformComponent source;
  source.SetPosition({3, -4, 5});
  source.SetRotation({15, -100, 60});
  source.SetScale({2.0f, 0.5f, 1.25f});
  source.SetPivot({1, 2, 3});

  TransformComponent copy;
  copy.SetPivot({1, 2, 3});
  copy.SetLocalMatrix(source.GetLocalMatrix());
  ExpectSameMatrix(copy.GetLocalMatrix(), source.GetLocalMatrix());
  EXPECT_NEAR(copy.GetPosition().x, 3.0f, 1e-4f);
  EXPECT_NEAR(copy.GetScale().y, 0.5f, 1e-4f);
}

// Standing still is a direction scripts ask for, and must not come back as
// something that is not a number.
WIESEL_TEST(DirectionOfNothingIsNothing) {
  TransformComponent transform;
  const glm::vec3 nothing(0.0f);
  EXPECT_TRUE(transform.LocalToWorldDirection(nothing) == nothing);
  EXPECT_TRUE(transform.WorldToLocalDirection(nothing) == nothing);
}
