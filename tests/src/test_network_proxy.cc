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
// Host-authoritative play means a client simulates its own character and
// nothing else. For that to be worth anything the character still has to
// collide with the objects the host owns, so a remote entity gets a kinematic
// proxy body driven by the snapshots rather than no body at all.
//

#include "networking/w_replication_types.h"
#include "physics/w_constraint.h"
#include "w_test.h"
#include "w_test_scene.h"

using namespace wiesel;
using namespace wiesel::test;

namespace {

// Marks an entity as owned by someone else, the way the replication manager
// does when it spawns an entity from a packet.
void MakeRemote(Entity& entity) {
  auto& net_id = entity.AddComponent<NetworkIdentityComponent>();
  net_id.net_id = 1;
  net_id.is_remote = true;
  net_id.pending_spawn = false;
}

}  // namespace

// The whole point: a locally simulated body must land on a remote one rather
// than passing through it.
WIESEL_TEST(LocalBodyCollidesWithRemoteProxy) {
  Scene scene;
  SetUpScene(scene);

  Entity platform = MakeBox(scene, {0.0f, 1.0f, 0.0f}, 2.0f, 100.0f);
  MakeRemote(platform);

  Entity local = MakeBox(scene, {0.0f, 6.0f, 0.0f}, 0.5f, 10.0f);

  StepN(scene, 300);

  // Rests on top of the remote box: 1.0 + 2.0 + 0.5.
  EXPECT_NEAR(local.GetComponent<TransformComponent>().GetPosition().y, 3.5f,
              0.05f);
}

// The proxy is kinematic, so gravity must not move it. A remote entity that
// fell locally would drift away from where the host says it is.
WIESEL_TEST(RemoteProxyIsNotSimulated) {
  Scene scene;
  SetUpScene(scene);

  Entity remote = MakeBox(scene, {0.0f, 5.0f, 0.0f}, 0.5f, 10.0f);
  MakeRemote(remote);

  StepN(scene, 300);

  EXPECT_NEAR(remote.GetComponent<TransformComponent>().GetPosition().y, 5.0f,
              0.001f);
}

// Snapshots arrive as transform writes, and the proxy has to follow them into
// the physics world or the collision shape sits where the object used to be.
WIESEL_TEST(RemoteProxyFollowsSnapshotWrites) {
  Scene scene;
  SetUpScene(scene);

  Entity platform = MakeBox(scene, {0.0f, 1.0f, 0.0f}, 2.0f, 100.0f);
  MakeRemote(platform);
  Entity local = MakeBox(scene, {0.0f, 6.0f, 0.0f}, 0.5f, 10.0f);
  StepN(scene, 300);

  // The host says the platform moved up; that is a transform write, which is
  // all a snapshot ever is.
  platform.GetComponent<TransformComponent>().SetPosition({0.0f, 2.0f, 0.0f});
  StepN(scene, 200);

  EXPECT_NEAR(local.GetComponent<TransformComponent>().GetPosition().y, 4.5f,
              0.05f);
}

// A remote entity's constraints belong to whoever simulates it. Building them
// locally would put the solver in a fight with the snapshots.
WIESEL_TEST(RemoteEntityBuildsNoConstraints) {
  Scene scene;
  SetUpScene(scene);

  Entity anchor = MakeBox(scene, {0.0f, 5.0f, 0.0f}, 0.5f, 1.0f);
  MakeRemote(anchor);

  auto& constraint = anchor.AddComponent<ConstraintComponent>();
  constraint.type = ConstraintType::Distance;
  constraint.anchor_b = {0.0f, 7.0f, 0.0f};
  constraint.min_distance = 0.0f;
  constraint.max_distance = 2.0f;

  StepN(scene, 60);

  EXPECT_TRUE(anchor.GetComponent<ConstraintComponent>().constraint_ptr ==
              nullptr);
}
