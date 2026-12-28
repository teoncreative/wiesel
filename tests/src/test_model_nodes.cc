//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "animation/w_animation.h"
#include "math/w_math.h"
#include "rendering/w_mesh.h"
#include "rendering/w_mesh_renderer.h"
#include "rendering/w_model_node.h"
#include "scene/w_components.h"
#include "scene/w_entity.h"
#include "scene/w_scene.h"
#include "systems/w_skinned_mesh_system.h"
#include "w_test.h"

using namespace wiesel;

namespace {

glm::mat4 Move(float x, float y, float z) {
  return glm::translate(glm::mat4(1.0f), {x, y, z});
}

// root (turned, like an importer's axis conversion)
//   body, with mesh 0, at (0, 1, 0)
//     barrel, a socket, 2 in front of the body
Model MakeGun() {
  Model model;
  NodeHierarchy& hierarchy = model.node_hierarchy;
  hierarchy.nodes.resize(3);
  hierarchy.root_index = 0;
  hierarchy.nodes[0].name = "root";
  hierarchy.nodes[0].local_transform =
      glm::rotate(glm::mat4(1.0f), glm::radians(90.0f), {0, 1, 0});
  hierarchy.nodes[1].name = "body";
  hierarchy.nodes[1].parent_index = 0;
  hierarchy.nodes[1].local_transform = Move(0, 1, 0);
  hierarchy.nodes[2].name = "barrel";
  hierarchy.nodes[2].parent_index = 1;
  hierarchy.nodes[2].local_transform = Move(0, 0, 2);
  for (int32_t i = 0; i < 3; i++) {
    hierarchy.node_name_to_index[hierarchy.nodes[i].name] = i;
  }

  auto mesh = std::make_shared<Mesh>();
  mesh->node_index = 1;
  model.meshes.push_back(mesh);
  return model;
}

void ExpectPosition(const glm::mat4& transform, float x, float y, float z) {
  EXPECT_NEAR(transform[3].x, x, 1e-4f);
  EXPECT_NEAR(transform[3].y, y, 1e-4f);
  EXPECT_NEAR(transform[3].z, z, 1e-4f);
}

}  // namespace

WIESEL_TEST(SocketIsFoundRelativeToTheMeshItSitsOn) {
  Model gun = MakeGun();
  glm::mat4 node;

  // As seen from the body mesh, the barrel is just its own offset: the
  // root's turn and the body's place cancel out.
  EXPECT_TRUE(FindModelNodeTransform(gun, "barrel", 0, node));
  ExpectPosition(node, 0, 0, 2);

  // In the model's space it carries the body's offset, and not the root.
  EXPECT_TRUE(FindModelNodeTransform(gun, "barrel", -1, node));
  ExpectPosition(node, 0, 1, 2);

  // An index past the meshes is the model's space too.
  EXPECT_TRUE(FindModelNodeTransform(gun, "barrel", 7, node));
  ExpectPosition(node, 0, 1, 2);

  EXPECT_TRUE(!FindModelNodeTransform(gun, "scope", 0, node));
}

WIESEL_TEST(SocketFollowsTheEntityDrawingTheMesh) {
  Model gun = MakeGun();
  Scene scene;
  Entity entity = scene.CreateEntity("gun");
  entity.AddComponent<MeshRendererComponent>().mesh_index = 0;
  // Turned a quarter around Y, so its forward is the world's +X.
  entity.GetComponent<TransformComponent>().SetTransformMatrix(
      Move(10, 0, 5) *
      glm::rotate(glm::mat4(1.0f), glm::radians(90.0f), {0, 1, 0}));

  glm::mat4 world;
  EXPECT_TRUE(
      FindEntityNodeTransform(scene, entity.handle(), gun, "barrel", world));
  ExpectPosition(world, 12, 0, 5);
  glm::vec3 forward = glm::normalize(glm::vec3(world[2]));
  EXPECT_NEAR(forward.x, 1.0f, 1e-4f);
  EXPECT_NEAR(forward.z, 0.0f, 1e-4f);

  EXPECT_TRUE(
      !FindEntityNodeTransform(scene, entity.handle(), gun, "scope", world));
}

// On an animated model the node is where the animation put it, on the entity
// the skeleton plays on.
WIESEL_TEST(BoneFollowsTheAnimationPose) {
  Model gun = MakeGun();
  Scene scene;
  Entity root = scene.CreateEntity("rig");
  root.GetComponent<TransformComponent>().SetTransformMatrix(Move(100, 0, 0));
  auto& skeleton =
      scene.GetRegistry().emplace<SkeletalAnimRuntime>(root.handle());
  skeleton.node_transforms = {glm::mat4(1.0f), Move(0, 1, 0), Move(0, 4, 9)};

  Entity mesh = scene.CreateEntity("mesh");
  auto& skinned = mesh.AddComponent<SkinnedMeshRendererComponent>();
  skinned.mesh_index = 0;
  skinned.skeleton_root = root.handle();
  // The mesh entity's own transform does not place a skinned mesh.
  mesh.GetComponent<TransformComponent>().SetTransformMatrix(Move(0, 50, 0));

  glm::mat4 world;
  EXPECT_TRUE(
      FindEntityNodeTransform(scene, mesh.handle(), gun, "barrel", world));
  ExpectPosition(world, 100, 4, 9);
  // Asked on the rig itself it is the same bone.
  EXPECT_TRUE(
      FindEntityNodeTransform(scene, root.handle(), gun, "barrel", world));
  ExpectPosition(world, 100, 4, 9);
  EXPECT_TRUE(
      !FindEntityNodeTransform(scene, mesh.handle(), gun, "scope", world));

  // Before the animation has run there is no pose, and the mesh entity's
  // own transform is not a stand-in for one.
  scene.GetRegistry().remove<SkeletalAnimRuntime>(root.handle());
  EXPECT_TRUE(
      !FindEntityNodeTransform(scene, mesh.handle(), gun, "barrel", world));
}

// --- Bone rotations laid over an animation ---

namespace {

// An arm along +X: root > shoulder > elbow > wrist, each a unit apart, each
// a bone.
Model MakeArm() {
  Model model;
  const char* names[] = {"root", "shoulder", "elbow", "wrist"};
  NodeHierarchy& hierarchy = model.node_hierarchy;
  hierarchy.nodes.resize(4);
  model.skeleton.bones.resize(4);
  for (int32_t i = 0; i < 4; i++) {
    NodeInfo& node = hierarchy.nodes[i];
    node.name = names[i];
    node.parent_index = i - 1;
    node.local_transform = i == 0 ? glm::mat4(1.0f) : Move(1, 0, 0);
    node.bone_index = i;
    if (i > 0) {
      hierarchy.nodes[i - 1].children.push_back(i);
    }
    hierarchy.node_name_to_index[node.name] = i;
    model.skeleton.bones[i].name = names[i];
    model.skeleton.bones[i].parent_index = i - 1;
    model.skeleton.bone_name_to_index[names[i]] = i;
    // The bind pose is the straight arm.
    model.skeleton.bones[i].inverse_bind_matrix =
        glm::inverse(Move(static_cast<float>(i), 0, 0));
  }
  return model;
}

glm::mat4 TurnZ(float degrees) {
  return glm::rotate(glm::mat4(1.0f), glm::radians(degrees), {0, 0, 1});
}

// The pose an animation that bends the elbow by `elbow` degrees leaves.
std::vector<glm::mat4> BentArm(float elbow) {
  std::vector<glm::mat4> pose(4);
  pose[0] = glm::mat4(1.0f);
  pose[1] = pose[0] * Move(1, 0, 0);
  pose[2] = pose[1] * Move(1, 0, 0) * TurnZ(elbow);
  pose[3] = pose[2] * Move(1, 0, 0);
  return pose;
}

// The arm with the elbow bent and rotations laid over it.
SkeletalAnimRuntime PosedArm(const Model& arm, float elbow,
                             std::vector<BonePoseOverride> overrides) {
  SkeletalAnimRuntime rig;
  rig.BuildRestPose(arm);
  rig.animated[2].rotation = glm::quat_cast(TurnZ(elbow));
  rig.bone_overrides = std::move(overrides);
  rig.FinishPose(arm, nullptr, glm::mat4(1.0f));
  return rig;
}

void ExpectSame(const glm::mat4& a, const glm::mat4& b) {
  for (int column = 0; column < 4; column++) {
    for (int row = 0; row < 4; row++) {
      EXPECT_NEAR(a[column][row], b[column][row], 1e-4f);
    }
  }
}

}  // namespace

// Turning the shoulder carries the elbow and the wrist along, and the elbow
// keeps the bend the animation gave it.
WIESEL_TEST(BoneRotationCarriesEverythingBelowWithItsAnimation) {
  Model arm = MakeArm();
  SkeletalAnimRuntime rig =
      PosedArm(arm, 90.0f, {{1, glm::quat_cast(TurnZ(90.0f)), 1.0f}});

  // By hand: the shoulder turned 90 around Z, then the animated elbow bend.
  glm::mat4 shoulder_pose = Move(1, 0, 0) * TurnZ(90.0f);
  glm::mat4 elbow_pose = shoulder_pose * Move(1, 0, 0) * TurnZ(90.0f);
  glm::mat4 wrist_pose = elbow_pose * Move(1, 0, 0);
  ExpectSame(rig.node_transforms[0], glm::mat4(1.0f));
  ExpectSame(rig.node_transforms[1], shoulder_pose);
  ExpectSame(rig.node_transforms[2], elbow_pose);
  ExpectSame(rig.node_transforms[3], wrist_pose);
  // The upper arm now points up and the forearm back along -X.
  ExpectPosition(rig.node_transforms[2], 1, 1, 0);
  ExpectPosition(rig.node_transforms[3], 0, 1, 0);

  for (int i = 0; i < 4; i++) {
    ExpectSame(
        rig.bone_matrices[i],
        rig.node_transforms[i] * arm.skeleton.bones[i].inverse_bind_matrix);
  }
}

WIESEL_TEST(BoneRotationsDoNotDependOnTheOrderTheyAreGivenIn) {
  Model arm = MakeArm();
  BonePoseOverride shoulder{1, glm::quat_cast(TurnZ(40.0f)), 1.0f};
  BonePoseOverride wrist{3, glm::quat_cast(TurnZ(-25.0f)), 1.0f};
  SkeletalAnimRuntime forward = PosedArm(arm, 30.0f, {shoulder, wrist});
  SkeletalAnimRuntime backward = PosedArm(arm, 30.0f, {wrist, shoulder});
  for (int i = 0; i < 4; i++) {
    ExpectSame(forward.node_transforms[i], backward.node_transforms[i]);
    ExpectSame(forward.bone_matrices[i], backward.bone_matrices[i]);
  }
  // Both took effect: the wrist is turned against its animated pose.
  glm::mat4 expected_wrist = Move(1, 0, 0) * TurnZ(40.0f) * Move(1, 0, 0) *
                             TurnZ(30.0f) * Move(1, 0, 0) * TurnZ(-25.0f);
  ExpectSame(forward.node_transforms[3], expected_wrist);
}

WIESEL_TEST(BoneRotationWeightScalesTheTurn) {
  Model arm = MakeArm();
  glm::quat turn = glm::quat_cast(TurnZ(90.0f));
  SkeletalAnimRuntime half = PosedArm(arm, 0.0f, {{1, turn, 0.5f}});
  ExpectSame(half.node_transforms[1], Move(1, 0, 0) * TurnZ(45.0f));

  // No weight leaves the pose as animated.
  SkeletalAnimRuntime none = PosedArm(arm, 0.0f, {{1, turn, 0.0f}});
  std::vector<glm::mat4> animated = BentArm(0.0f);
  for (int i = 0; i < 4; i++) {
    ExpectSame(none.node_transforms[i], animated[i]);
  }
}

// A bone the model does not have is ignored, as when a script still names
// bones by the indices of a model the rig had before.
WIESEL_TEST(BoneRotationForAMissingBoneIsIgnored) {
  Model arm = MakeArm();
  glm::quat turn = glm::quat_cast(TurnZ(90.0f));
  SkeletalAnimRuntime rig =
      PosedArm(arm, 20.0f, {{17, turn, 1.0f}, {-1, turn, 1.0f}});
  std::vector<glm::mat4> animated = BentArm(20.0f);
  for (int i = 0; i < 4; i++) {
    ExpectSame(rig.node_transforms[i], animated[i]);
  }
}

// Setting a bone twice replaces its rotation; clearing brings the animated
// pose back on the next frame.
WIESEL_TEST(RigKeepsOneRotationPerBone) {
  SkeletalAnimRuntime rig;
  rig.SetBoneOverride(1, glm::quat_cast(TurnZ(10.0f)), 1.0f);
  rig.SetBoneOverride(2, glm::quat_cast(TurnZ(20.0f)), 0.5f);
  rig.SetBoneOverride(1, glm::quat_cast(TurnZ(30.0f)), 1.0f);
  EXPECT_TRUE(rig.bone_overrides.size() == 2);
  EXPECT_TRUE(rig.pose_dirty);
  ExpectSame(glm::toMat4(rig.bone_overrides[0].rotation), TurnZ(30.0f));

  rig.pose_dirty = false;
  rig.ClearBoneOverride(7);
  EXPECT_TRUE(!rig.pose_dirty);
  rig.ClearBoneOverride(1);
  EXPECT_TRUE(rig.pose_dirty);
  EXPECT_TRUE(rig.bone_overrides.size() == 1);
  rig.ClearBoneOverrides();
  EXPECT_TRUE(rig.bone_overrides.empty());
  rig.SetBoneOverride(-1, glm::quat_cast(TurnZ(30.0f)), 1.0f);
  EXPECT_TRUE(rig.bone_overrides.empty());
}

// --- A rig and the model it plays ---

namespace {

// A rig named by one skinned mesh that draws `model`.
struct TestRig {
  Scene scene;
  Entity root;
  Entity mesh;

  explicit TestRig(AssetHandle model) {
    root = scene.CreateEntity("rig");
    mesh = AddMesh(model);
  }

  Entity AddMesh(AssetHandle model) {
    Entity entity = scene.CreateEntity("mesh");
    auto& skinned = entity.AddComponent<SkinnedMeshRendererComponent>();
    skinned.model_handle = model;
    skinned.skeleton_root = root.handle();
    return entity;
  }

  void Bind() { SkinnedMeshSystem::BindRigs(scene.GetRegistry()); }

  SkeletalAnimRuntime* Runtime() {
    return scene.GetRegistry().try_get<SkeletalAnimRuntime>(root.handle());
  }
};

}  // namespace

// Everything a rig holds by node or bone index belongs to its model, so
// none of it survives another one. The palette its meshes draw with does.
WIESEL_TEST(RigOnAnotherModelStartsOver) {
  Model arm = MakeArm();
  Model gun = MakeGun();
  AssetHandle arm_handle = AssetHandle::Generate();
  AssetHandle gun_handle = AssetHandle::Generate();
  auto palette = std::make_shared<BonePalette>();

  SkeletalAnimRuntime rig;
  rig.SetModel(arm_handle);
  rig.palette = palette;
  rig.BuildRestPose(arm);
  rig.initialized = true;
  rig.model_version = 3;
  EXPECT_TRUE(rig.node_transforms.size() == 4);
  EXPECT_TRUE(rig.bone_matrices.size() == 4);
  ExpectPosition(rig.node_transforms[3], 3, 0, 0);

  // The wrist is node 3 of the arm. The gun has no such node.
  rig.SetBoneOverride(3, glm::quat_cast(TurnZ(90.0f)), 1.0f);
  rig.SetReachTarget({"wrist", {1.0f, 1.0f, 0.0f}, std::nullopt, 1.0f});

  rig.SetModel(gun_handle);
  EXPECT_TRUE(rig.model_handle == gun_handle);
  EXPECT_TRUE(rig.bone_overrides.empty());
  EXPECT_TRUE(rig.reach_targets.empty());
  EXPECT_TRUE(rig.animated.empty());
  EXPECT_TRUE(rig.node_transforms.empty());
  EXPECT_TRUE(!rig.initialized);
  EXPECT_TRUE(rig.model_version == 0);
  EXPECT_TRUE(rig.palette == palette);

  rig.BuildRestPose(gun);
  EXPECT_TRUE(rig.node_transforms.size() == 3);
  EXPECT_TRUE(rig.bone_matrices.empty());

  // The same model loaded again is another model as well.
  rig.SetBoneOverride(1, glm::quat_cast(TurnZ(90.0f)), 1.0f);
  rig.SetModel(gun_handle);
  EXPECT_TRUE(rig.bone_overrides.empty());
  EXPECT_TRUE(rig.node_transforms.empty());
}

// The asset version tells a model loaded again from the one the rig is on.
WIESEL_TEST(RigStartsOverOnlyWhenItsModelIsLoadedAgain) {
  Model arm = MakeArm();
  Model gun = MakeGun();
  SkeletalAnimRuntime rig;
  rig.SetModel(AssetHandle::Generate());

  // What a script set while the model was still loading is kept.
  rig.SetBoneOverride(2, glm::quat_cast(TurnZ(45.0f)), 1.0f);
  rig.SyncModel(nullptr, 0);
  EXPECT_TRUE(!rig.initialized);
  rig.SyncModel(&arm, 1);
  EXPECT_TRUE(rig.initialized);
  EXPECT_TRUE(rig.model_version == 1);
  EXPECT_TRUE(rig.node_transforms.size() == 4);
  EXPECT_TRUE(rig.bone_overrides.size() == 1);

  // The same version, frame after frame, touches nothing: not the bone
  // rotations and not the pose the animation left.
  rig.node_transforms[3] = Move(0, 7, 0);
  for (int frame = 0; frame < 3; frame++) {
    rig.SyncModel(&arm, 1);
  }
  EXPECT_TRUE(rig.bone_overrides.size() == 1);
  ExpectPosition(rig.node_transforms[3], 0, 7, 0);

  // Unloaded with nothing loaded in its place yet, the rig is left alone.
  rig.SyncModel(nullptr, 1);
  EXPECT_TRUE(rig.initialized);
  EXPECT_TRUE(rig.bone_overrides.size() == 1);
  ExpectPosition(rig.node_transforms[3], 0, 7, 0);

  // Loaded again, here as a file with other nodes: the rig starts over on it.
  rig.SyncModel(&gun, 2);
  EXPECT_TRUE(rig.initialized);
  EXPECT_TRUE(rig.model_version == 2);
  EXPECT_TRUE(rig.bone_overrides.empty());
  EXPECT_TRUE(rig.node_transforms.size() == 3);
  EXPECT_TRUE(rig.bone_matrices.empty());
}

WIESEL_TEST(RigGivesItsPoseToThePalette) {
  Model arm = MakeArm();
  SkeletalAnimRuntime rig;
  rig.palette = std::make_shared<BonePalette>();
  rig.BuildRestPose(arm);
  EXPECT_TRUE(rig.palette->bones() == rig.bone_matrices);

  // A pose made later replaces it.
  rig.SetBoneOverride(1, glm::quat_cast(TurnZ(90.0f)), 1.0f);
  std::vector<glm::mat4> before = rig.palette->bones();
  rig.FinishPose(arm, nullptr, glm::mat4(1.0f));
  EXPECT_TRUE(rig.palette->bones() != before);
  EXPECT_TRUE(rig.palette->bones() == rig.bone_matrices);

  // The buffer has room for so many and no more.
  std::vector<glm::mat4> many(WIESEL_MAX_BONES + 10, glm::mat4(1.0f));
  rig.palette->Set(many);
  EXPECT_TRUE(rig.palette->bones().size() == WIESEL_MAX_BONES);

  // Without a palette, as headless, there is nothing to do.
  SkeletalAnimRuntime headless;
  headless.BuildRestPose(arm);
  EXPECT_TRUE(!headless.palette);
}

WIESEL_TEST(RigIsCreatedOnTheModelItsMeshDraws) {
  AssetHandle arm = AssetHandle::Generate();
  TestRig rig(arm);
  EXPECT_TRUE(rig.Runtime() == nullptr);
  rig.Bind();
  EXPECT_TRUE(rig.Runtime() != nullptr);
  EXPECT_TRUE(rig.Runtime()->model_handle == arm);
}

// The frames in which nothing changes must not touch the rig: a reset there
// would drop the rotations a script set once and keeps.
WIESEL_TEST(RigKeepsItsBoneRotationsWhileItsModelStays) {
  AssetHandle arm = AssetHandle::Generate();
  TestRig rig(arm);
  rig.Bind();
  rig.Runtime()->SetBoneOverride(2, glm::quat_cast(TurnZ(45.0f)), 1.0f);
  rig.Runtime()->initialized = true;

  for (int frame = 0; frame < 3; frame++) {
    rig.Bind();
  }
  EXPECT_TRUE(rig.Runtime()->bone_overrides.size() == 1);
  EXPECT_TRUE(rig.Runtime()->initialized);
}

WIESEL_TEST(RigDropsItsBoneRotationsWhenItsMeshGetsAnotherModel) {
  AssetHandle arm = AssetHandle::Generate();
  AssetHandle gun = AssetHandle::Generate();
  TestRig rig(arm);
  rig.Bind();
  rig.Runtime()->SetBoneOverride(2, glm::quat_cast(TurnZ(45.0f)), 1.0f);

  rig.mesh.GetComponent<SkinnedMeshRendererComponent>().model_handle = gun;
  rig.Bind();
  EXPECT_TRUE(rig.Runtime()->model_handle == gun);
  EXPECT_TRUE(rig.Runtime()->bone_overrides.empty());

  // And it stays on the new one.
  rig.Runtime()->SetBoneOverride(1, glm::quat_cast(TurnZ(45.0f)), 1.0f);
  rig.Bind();
  EXPECT_TRUE(rig.Runtime()->model_handle == gun);
  EXPECT_TRUE(rig.Runtime()->bone_overrides.size() == 1);
}

// Meshes of two models on one rig must not pass it back and forth: it stays
// on the model it has until no mesh draws that any more.
WIESEL_TEST(RigKeepsItsModelWhileAMeshStillDrawsIt) {
  AssetHandle body = AssetHandle::Generate();
  AssetHandle outfit = AssetHandle::Generate();
  TestRig rig(body);
  rig.Bind();
  rig.Runtime()->SetBoneOverride(2, glm::quat_cast(TurnZ(45.0f)), 1.0f);

  Entity outfit_mesh = rig.AddMesh(outfit);
  Entity unset_mesh = rig.AddMesh(AssetHandle());
  for (int frame = 0; frame < 3; frame++) {
    rig.Bind();
    EXPECT_TRUE(rig.Runtime()->model_handle == body);
    EXPECT_TRUE(rig.Runtime()->bone_overrides.size() == 1);
  }

  rig.mesh.RemoveComponent<SkinnedMeshRendererComponent>();
  rig.Bind();
  EXPECT_TRUE(rig.Runtime()->model_handle == outfit);
  EXPECT_TRUE(rig.Runtime()->bone_overrides.empty());

  // A mesh with no model gives the rig nothing to move to.
  rig.Runtime()->SetBoneOverride(1, glm::quat_cast(TurnZ(45.0f)), 1.0f);
  outfit_mesh.RemoveComponent<SkinnedMeshRendererComponent>();
  rig.Bind();
  EXPECT_TRUE(rig.Runtime()->model_handle == outfit);
  EXPECT_TRUE(rig.Runtime()->bone_overrides.size() == 1);
  EXPECT_TRUE(unset_mesh.HasComponent<SkinnedMeshRendererComponent>());
}

WIESEL_TEST(MeshWithoutAModelOrARigMakesNoRig) {
  TestRig rig{AssetHandle()};
  rig.Bind();
  EXPECT_TRUE(rig.Runtime() == nullptr);

  auto& skinned = rig.mesh.GetComponent<SkinnedMeshRendererComponent>();
  skinned.model_handle = AssetHandle::Generate();
  skinned.skeleton_root = entt::null;
  rig.Bind();
  EXPECT_TRUE(rig.Runtime() == nullptr);
}
