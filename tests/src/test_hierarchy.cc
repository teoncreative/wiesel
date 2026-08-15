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

#include "scene/w_components.h"
#include "scene/w_entity.h"
#include "scene/w_scene.h"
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
