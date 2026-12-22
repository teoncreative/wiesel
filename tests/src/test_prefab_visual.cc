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
// Prefab instantiation as the way a runtime-spawned entity gets a visual.
// MeshRendererComponent has no C# binding, so a script that builds entities
// with CreateEntity can give them a body and a collider but never a mesh: the
// rope came out invisible for exactly that reason. Spawning from a prefab is
// the only route, which makes it worth pinning that a prefab actually carries
// its renderer, its collider and its body across an instantiation.
//

#include <nlohmann/json.hpp>

#include "rendering/w_mesh_renderer.h"
#include "scene/w_prefab.h"
#include "w_test.h"
#include "w_test_scene.h"

using namespace wiesel;
using namespace wiesel::test;

namespace {

// Shaped like assets/rope_segment.wprefab in the game project. Built inline so
// the test says what it depends on rather than reaching into a project this
// suite does not otherwise know about.
nlohmann::json RopeSegmentJson() {
  return nlohmann::json::parse(R"({
    "name": "RopeSegment",
    "Transform": {
      "pivot": [0.0, 0.0, 0.0],
      "position": [0.0, 0.0, 0.0],
      "rotation": [0.0, 0.0, 0.0],
      "scale": [0.12, 0.12, 0.12]
    },
    "MeshRenderer": {
      "model_handle": "00000000-0000-4000-8000-000000000002",
      "mesh_index": 0,
      "enable_rendering": true,
      "receive_shadows": false
    },
    "SphereCollider": {
      "offset": [0.0, 0.0, 0.0],
      "radius": 0.5,
      "is_trigger": false,
      "is_one_way": false,
      "collision_group": 1
    },
    "RigidBody": {
      "type": 2,
      "mass": 1.0,
      "friction": 0.4,
      "restitution": 0.0,
      "linear_damping": 0.05,
      "angular_damping": 0.4,
      "motion_quality": 0
    }
  })");
}

// What Prefab::Instantiate does with the file.
Entity InstantiateRopeSegment(Scene& scene) {
  return Prefab::DeserializeEntityTree(scene, RopeSegmentJson(),
                                       EntityIds::Fresh);
}

}  // namespace

WIESEL_TEST(PrefabCarriesMeshRenderer) {
  Scene scene;
  SetUpScene(scene);

  Entity entity = InstantiateRopeSegment(scene);
  EXPECT_TRUE(entity);

  // Without this the entity simulates perfectly and draws nothing, which is
  // how the rope managed to be built, replicated and completely invisible.
  EXPECT_TRUE(entity.HasComponent<MeshRendererComponent>());

  auto& mr = entity.GetComponent<MeshRendererComponent>();
  EXPECT_TRUE(mr.model_handle.ToString() ==
              "00000000-0000-4000-8000-000000000002");
  EXPECT_TRUE(mr.mesh_index == 0);
  EXPECT_TRUE(mr.enable_rendering);
}

// A script tints one enemy to flash it. Every instance of the prefab shares
// the material asset, so the tint has to live on the instance alone.
WIESEL_TEST(TintingOnePrefabInstanceLeavesTheOthersAlone) {
  Scene scene;
  SetUpScene(scene);

  Entity first = InstantiateRopeSegment(scene);
  Entity second = InstantiateRopeSegment(scene);
  auto& first_mr = first.GetComponent<MeshRendererComponent>();
  auto& second_mr = second.GetComponent<MeshRendererComponent>();

  EnsureMaterialInstance(first_mr).SetColorTint({1.0f, 0.0f, 0.0f, 1.0f});

  EXPECT_TRUE(first_mr.material_instance->HasOverride("color_tint"));
  EXPECT_NEAR(first_mr.material_instance->GetColorTint().g, 0.0f, 1e-5f);
  EXPECT_TRUE(second_mr.material_instance != first_mr.material_instance);
  EXPECT_TRUE(!EnsureMaterialInstance(second_mr).HasOverride("color_tint"));
  EXPECT_NEAR(EnsureMaterialInstance(second_mr).GetColorTint().g, 1.0f, 1e-5f);
}

WIESEL_TEST(PrefabCarriesBodyAndCollider) {
  Scene scene;
  SetUpScene(scene);

  Entity entity = InstantiateRopeSegment(scene);
  EXPECT_TRUE(entity.HasComponent<SphereColliderComponent>());
  EXPECT_TRUE(entity.HasComponent<RigidBodyComponent>());

  // The prefab scales the whole entity down rather than shrinking the collider,
  // so the authored radius stays 0.5 and physics applies the 0.12 scale to it.
  // Reading 0.5 here and expecting a half meter rope segment is the trap.
  EXPECT_NEAR(entity.GetComponent<SphereColliderComponent>().radius, 0.5f,
              0.001f);
  EXPECT_NEAR(entity.GetComponent<TransformComponent>().GetScale().x, 0.12f,
              0.001f);
  EXPECT_TRUE(entity.GetComponent<RigidBodyComponent>().type ==
              RigidBodyType::Dynamic);
}
