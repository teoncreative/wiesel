//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "animation/w_animation_clip_asset.h"
#include "animation/w_animation_player.h"
#include "asset/w_asset_manager.h"
#include "core/w_reflect_facade.h"
#include "core/w_reflect_init.h"
#include "math/w_math.h"
#include "particles/w_particle_component.h"
#include "rendering/w_mesh.h"
#include "scene/w_components.h"
#include "scene/w_entity.h"
#include "scene/w_scene.h"
#include "systems/w_animation_system.h"
#include "systems/w_transform_system.h"
#include "w_engine.h"
#include "w_test.h"

using namespace wiesel;

namespace {
// Tests run without Engine::InitEngine. An explicit instantiation may name a
// private member, which is how they get an asset manager.
template <auto kMember>
struct Open {
  friend std::unique_ptr<AssetManager>* AssetSlot() { return kMember; }
};

std::unique_ptr<AssetManager>* AssetSlot();
template struct Open<&Engine::asset_manager_>;

struct Assets {
  Assets() { *AssetSlot() = std::make_unique<AssetManager>(); }

  ~Assets() { AssetSlot()->reset(); }

  template <typename T>
  AssetHandle Add(AssetType type, std::shared_ptr<T> data) {
    std::string name = "test" + AssetHandle::Generate().ToString();
    AssetHandle handle =
        Engine::asset_manager().Register(name, type, "app://" + name);
    Engine::asset_manager().Store(handle, std::move(data));
    return handle;
  }
};

const glm::vec3 kX = {1.0f, 0.0f, 0.0f};
const glm::vec3 kZ = {0.0f, 0.0f, 1.0f};
const float kStep = 1.0f / 60.0f;

glm::quat Turn(float degrees, glm::vec3 axis) {
  return glm::angleAxis(glm::radians(degrees), glm::normalize(axis));
}

float Apart(const glm::quat& a, const glm::quat& b) {
  return glm::degrees(2.0f *
                      std::acos(std::min(1.0f, std::abs(glm::dot(a, b)))));
}

// Shoulder, elbow bent to the front, hand.
std::shared_ptr<Model> MakeArm(float scale = 1.0f) {
  auto model = std::make_shared<Model>();
  auto add = [&](const char* name, int parent, glm::vec3 at) {
    NodeInfo node;
    node.name = name;
    node.parent_index = parent;
    int index = static_cast<int>(model->node_hierarchy.nodes.size());
    node.bone_index = index;
    NodeTransform local;
    local.position = at;
    if (parent < 0) {
      local.scale = glm::vec3(scale);
    }
    node.local_transform = glm::translate(glm::mat4(1.0f), local.position) *
                           glm::scale(glm::mat4(1.0f), local.scale);
    model->node_hierarchy.nodes.push_back(node);
    model->node_hierarchy.node_name_to_index[name] = index;
    model->skeleton.bones.push_back({name, parent, glm::mat4(1.0f)});
  };
  add("Root", -1, {0.0f, 0.0f, 0.0f});
  add("Arm", 0, glm::vec3(0.0f, 1.0f, 0.0f) / scale);
  add("ForeArm", 1, glm::vec3(0.3f, 0.0f, 0.3f) / scale);
  add("Hand", 2, glm::vec3(0.3f, 0.0f, -0.3f) / scale);
  return model;
}

enum { kRoot, kArm, kForeArm, kHand };

std::shared_ptr<AnimClipAssetData> TurnClip(float from, float to,
                                            float seconds = 1.0f,
                                            bool loop = true) {
  auto clip = std::make_shared<AnimClipAssetData>();
  clip->duration = 30.0f * seconds;
  clip->ticks_per_second = 30.0f;
  clip->loop = loop;
  AnimationChannel channel;
  channel.node_name = "Arm";
  channel.rotation_keys = {{0.0f, Turn(from, kZ)}};
  if (seconds > 0.0f) {
    channel.rotation_keys.push_back({clip->duration, Turn(to, kZ)});
  }
  clip->bone_channels.push_back(channel);
  return clip;
}

struct Shelf {
  std::map<std::string, std::shared_ptr<const AnimClipAssetData>> clips;

  AssetHandle Add(std::shared_ptr<const AnimClipAssetData> clip) {
    AssetHandle handle = AssetHandle::Generate();
    clips[handle.ToString()] = std::move(clip);
    return handle;
  }

  AnimationPlayer::ClipSource Source() {
    return [this](AssetHandle handle) {
      return clips[handle.ToString()];
    };
  }
};

AnimationState State(const std::string& name, AssetHandle clip) {
  AnimationState state;
  state.name = name;
  state.motion.points.push_back({clip});
  return state;
}

LocalPose Step(AnimationPlayer& player, Shelf& shelf,
               const std::shared_ptr<Model>& model, float dt = kStep) {
  player.Advance(dt, shelf.Source());
  LocalPose pose = RestPose(model->node_hierarchy);
  player.Evaluate(model, pose);
  return pose;
}

float ArmAngle(const LocalPose& pose) {
  glm::quat q = pose[kArm].rotation;
  return glm::degrees(2.0f * std::atan2(q.z, q.w));
}

struct RigScene {
  Assets assets;
  Scene scene;
  Entity rig;
  std::shared_ptr<Model> model;
  AnimationSystem system;

  explicit RigScene(std::shared_ptr<Model> with) : model(std::move(with)) {
    rig = scene.CreateEntity("rig");
    auto& skel = scene.GetRegistry().emplace<SkeletalAnimRuntime>(rig.handle());
    skel.model_handle = assets.Add(AssetType::Model, model);
    skel.BuildRestPose(*model);
    skel.initialized = true;
  }

  SkeletalAnimRuntime& Skel() {
    return scene.GetRegistry().get<SkeletalAnimRuntime>(rig.handle());
  }
};
}  // namespace

// --- Attachments ---

WIESEL_TEST(AttachmentUnderAScaledParentKeepsItsSize) {
  RigScene s(MakeArm());
  Entity group = s.scene.CreateEntity("props");
  s.scene.LinkEntities(s.rig.handle(), group.handle(), false);
  group.GetComponent<TransformComponent>().SetScale({2.0f, 2.0f, 2.0f});
  Entity gun = s.scene.CreateEntity("gun");
  s.scene.LinkEntities(group.handle(), gun.handle(), false);
  gun.AddComponent<BoneAttachmentComponent>().bone = "Hand";
  for (int i = 0; i < 10; i++) {
    s.system.Update(s.scene, kStep);
  }
  EXPECT_NEAR(gun.GetComponent<TransformComponent>().GetScale().x, 1.0f, 1e-3f);
}

WIESEL_TEST(AttachmentKeepsItsSizeOverTime) {
  RigScene s(MakeArm(0.01f));
  s.rig.GetComponent<TransformComponent>().SetRotation({13.0f, 57.0f, 21.0f});
  s.rig.GetComponent<TransformComponent>().SetScale({1.3f, 1.3f, 1.3f});
  Entity gun = s.scene.CreateEntity("gun");
  s.scene.LinkEntities(s.rig.handle(), gun.handle(), false);
  gun.AddComponent<BoneAttachmentComponent>().bone = "Hand";
  for (int i = 0; i < 20000; i++) {
    s.Skel().animated[kArm].rotation = Turn(i * 0.7f, {0.3f, 1.0f, 0.2f});
    s.Skel().pose_dirty = true;
    s.system.Update(s.scene, kStep);
  }
  glm::vec3 scale = gun.GetComponent<TransformComponent>().GetScale();
  EXPECT_NEAR(scale.x, 1.0f, 1e-3f);
  EXPECT_NEAR(scale.y, 1.0f, 1e-3f);
  EXPECT_NEAR(scale.z, 1.0f, 1e-3f);
}

WIESEL_TEST(AttachmentOnATinyBoneFollowsIt) {
  RigScene s(MakeArm(0.004f));
  s.Skel().animated[kHand].rotation = Turn(90.0f, kZ);
  s.Skel().pose_dirty = true;
  Entity gun = s.scene.CreateEntity("gun");
  s.scene.LinkEntities(s.rig.handle(), gun.handle(), false);
  gun.AddComponent<BoneAttachmentComponent>().bone = "Hand";
  s.system.Update(s.scene, kStep);
  auto& transform = gun.GetComponent<TransformComponent>();
  EXPECT_NEAR(transform.GetPosition().y, 1.0f, 1e-3f);
  EXPECT_NEAR(transform.GetRotation().z, 90.0f, 0.1f);
}

// --- Matrices ---

WIESEL_TEST(SmallScalesSurviveTheTripThroughATransform) {
  for (float scale : {0.01f, 0.004f, 0.001f}) {
    glm::mat4 matrix = glm::translate(glm::mat4(1.0f), {1.0f, 2.0f, 3.0f}) *
                       glm::scale(glm::mat4(1.0f), glm::vec3(scale));
    NodeTransform t = NodeTransform::FromMatrix(matrix);
    EXPECT_NEAR(t.position.x, 1.0f, 1e-4f);
    EXPECT_NEAR(t.scale.x, scale, 1e-5f);
  }
}

WIESEL_TEST(HiddenNodeStaysHidden) {
  auto model = MakeArm();
  model->node_hierarchy.nodes[kHand].local_transform =
      glm::translate(glm::mat4(1.0f), {0.3f, 0.0f, 0.0f}) *
      glm::scale(glm::mat4(1.0f), glm::vec3(0.0f));
  LocalPose rest = RestPose(model->node_hierarchy);
  EXPECT_NEAR(rest[kHand].scale.x, 0.0f, 1e-5f);
}

// --- Speed below zero ---

WIESEL_TEST(TransitionEndsWhilePlayingBackwards) {
  auto model = MakeArm();
  Shelf shelf;
  auto controller = std::make_shared<AnimationController>();
  AnimationLayer layer;
  layer.default_state = "A";
  layer.states = {State("A", shelf.Add(TurnClip(0, 0))),
                  State("B", shelf.Add(TurnClip(40, 40)))};
  controller->layers = {layer};
  AnimationPlayer player;
  player.SetController(controller);
  for (int i = 0; i < 10; i++) {
    Step(player, shelf, model);
  }
  player.Play("B", 0.2f);
  LocalPose pose;
  for (int i = 0; i < 60; i++) {
    pose = Step(player, shelf, model, -kStep);
    if (i % 12 == 0) {}
  }
  EXPECT_NEAR(player.TransitionProgress(), 1.0f, 1e-4f);
  EXPECT_NEAR(ArmAngle(pose), 40.0f, 0.5f);
}

WIESEL_TEST(FadeGetsThereWhilePlayingBackwards) {
  auto model = MakeArm();
  Shelf shelf;
  auto controller = std::make_shared<AnimationController>();
  controller->parameters["armed"] = AnimParam::MakeBool(false);
  controller->parameters["armed"].fade = 0.2f;
  AnimationLayer layer;
  layer.default_state = "A";
  layer.states = {State("A", shelf.Add(TurnClip(0, 0)))};
  controller->layers = {layer};
  AnimationPlayer player;
  player.SetController(controller);
  Step(player, shelf, model, -kStep);
  player.SetBool("armed", true);
  for (int i = 0; i < 60; i++) {
    Step(player, shelf, model, -kStep);
  }
  EXPECT_NEAR(player.Number("armed", 0.0f), 1.0f, 0.1f);
}

// --- The end of a motion ---

WIESEL_TEST(LeavingAtTheEndDoesNotShowTheStart) {
  auto model = MakeArm();
  Shelf shelf;
  auto controller = std::make_shared<AnimationController>();
  AnimationLayer layer;
  layer.default_state = "Punch";
  // Clips that come with a model all loop.
  layer.states = {State("Punch", shelf.Add(TurnClip(0, 90))),
                  State("Hold", shelf.Add(TurnClip(90, 90)))};
  AnimationTransition out;
  out.from_state = "Punch";
  out.to_state = "Hold";
  out.blend_duration = 0.2f;
  out.exit_time = 1.0f;
  layer.transitions = {out};
  controller->layers = {layer};
  AnimationPlayer player;
  player.SetController(controller);
  float lowest = 90.0f;
  for (int i = 0; i < 90; i++) {
    float angle = ArmAngle(Step(player, shelf, model));
    if (i >= 56 && i < 74) {}
    if (i >= 50) {
      lowest = std::min(lowest, angle);
    }
  }
  EXPECT_GT(lowest, 70.0f);
}

WIESEL_TEST(AStillPoseIsOverAtOnce) {
  auto model = MakeArm();
  Shelf shelf;
  auto controller = std::make_shared<AnimationController>();
  AnimationLayer layer;
  layer.default_state = "Pose";
  layer.states = {State("Pose", shelf.Add(TurnClip(30, 30, 0.0f, false))),
                  State("Next", shelf.Add(TurnClip(90, 90)))};
  AnimationTransition out;
  out.from_state = "Pose";
  out.to_state = "Next";
  out.exit_time = 1.0f;
  layer.transitions = {out};
  controller->layers = {layer};
  AnimationPlayer player;
  player.SetController(controller);
  for (int i = 0; i < 600; i++) {
    Step(player, shelf, model);
  }
  EXPECT_TRUE(player.CurrentState() == "Next");
}

WIESEL_TEST(AnEmptyStateIsOverAtOnce) {
  auto model = MakeArm();
  Shelf shelf;
  auto controller = std::make_shared<AnimationController>();
  AnimationLayer layer;
  layer.default_state = "Empty";
  AnimationState empty;
  empty.name = "Empty";
  layer.states = {empty, State("Next", shelf.Add(TurnClip(90, 90)))};
  AnimationTransition out;
  out.from_state = "Empty";
  out.to_state = "Next";
  out.exit_time = 1.0f;
  layer.transitions = {out};
  controller->layers = {layer};
  AnimationPlayer player;
  player.SetController(controller);
  for (int i = 0; i < 600; i++) {
    Step(player, shelf, model);
  }
  EXPECT_TRUE(player.CurrentState() == "Next");
}

// --- Blends ---

WIESEL_TEST(BackwardsIsBackwardsWithoutStrafing) {
  Motion motion;
  motion.kind = MotionKind::Directions;
  for (glm::vec2 at : {glm::vec2(0, 0), glm::vec2(0, 2), glm::vec2(0, -1.5f)}) {
    MotionPoint point;
    point.at = at;
    motion.points.push_back(point);
  }
  for (float side : {-1.0f, -0.05f, 0.0f, 0.05f, 1.0f}) {
    std::vector<float> w = BlendWeights(motion, {side, -1.5f});
  }
  std::vector<float> left = BlendWeights(motion, {-0.05f, -1.5f});
  std::vector<float> right = BlendWeights(motion, {0.05f, -1.5f});
  EXPECT_NEAR(left[1], right[1], 0.05f);
  EXPECT_LT(right[1], 0.1f);
}

WIESEL_TEST(ThreeDirectionsMoveWithoutJumps) {
  for (auto places : std::vector<std::vector<glm::vec2>>{
           {{0, 0}, {0, 2}, {2, 0}, {-2, 0}},
           {{0, 0}, {0, 2}, {0, -2}, {2, 0}, {-2, 0}},
           {{0, 0}, {0, 2}, {1.7f, -1}, {-1.7f, -1}},
           {{0, 2}, {0, -2}, {2, 0}, {-2, 0}}}) {
    Motion motion;
    motion.kind = MotionKind::Directions;
    for (glm::vec2 at : places) {
      MotionPoint point;
      point.at = at;
      motion.points.push_back(point);
    }
    float worst = 0.0f;
    std::vector<float> last;
    for (int i = 0; i <= 3600; i++) {
      float angle = glm::radians(i * 0.1f);
      std::vector<float> w = BlendWeights(
          motion, {1.6f * std::sin(angle), 1.6f * std::cos(angle)});
      for (size_t k = 0; k < last.size(); k++) {
        if (std::abs(w[k] - last[k]) > worst) {
          worst = std::abs(w[k] - last[k]);
        }
      }
      last = w;
    }
    EXPECT_LT(worst, 0.02f);
  }
}

WIESEL_TEST(ParameterThatIsNoNumberStillGivesWeights) {
  Motion motion;
  motion.points.resize(3);
  motion.points[1].at.x = 1.0f;
  motion.points[2].at.x = 2.0f;
  for (MotionKind kind : {MotionKind::Line, MotionKind::Plane}) {
    motion.kind = kind;
    std::vector<float> w = BlendWeights(motion, {std::nanf(""), 0.0f});
    EXPECT_NEAR(w[0] + w[1] + w[2], 1.0f, 1e-3f);
  }
}

// --- Constraints ---

WIESEL_TEST(ReachFadesInWithItsPole) {
  auto model = MakeArm();
  AnimationController controller;
  RigConstraint hold;
  ReachConstraint reach;
  reach.bone = "Hand";
  reach.target = "Root";
  reach.position = {0.5f, 1.1f, 0.0f};
  reach.rotation_weight = 0.0f;
  reach.pole = {0.0f, -1.0f, 0.0f};
  hold.settings = reach;
  LocalPose rest = RestPose(model->node_hierarchy);
  auto number = [](const std::string&, float fallback) {
    return fallback;
  };
  glm::vec3 last = ModelPose(model->node_hierarchy, rest).At(kForeArm).position;
  float worst = 0.0f;
  for (int i = 0; i <= 100; i++) {
    hold.weight = i * 0.01f;
    controller.constraints = {hold};
    LocalPose pose = rest;
    ApplyConstraints(model->node_hierarchy, rest, &controller, number, {},
                     pose);
    glm::vec3 elbow =
        ModelPose(model->node_hierarchy, pose).At(kForeArm).position;
    worst = std::max(worst, glm::distance(elbow, last));
    if (i < 3) {}
    last = elbow;
  }
  EXPECT_LT(worst, 0.05f);
}

WIESEL_TEST(TwistKeepsTheHandOnItsTarget) {
  auto model = MakeArm();
  LocalPose rest = RestPose(model->node_hierarchy);
  LocalPose pose = rest;
  // The motion holds the hand a little elsewhere on the forearm than at rest.
  pose[kHand].position = {0.36f, 0.08f, -0.2f};
  glm::vec3 to(0.3f, 1.2f, 0.2f);
  std::vector<ReachTarget> targets = {{"Hand", to, Turn(80.0f, kX), 1.0f}};
  auto number = [](const std::string&, float fallback) {
    return fallback;
  };
  ApplyConstraints(model->node_hierarchy, rest, nullptr, number, targets, pose);
  glm::vec3 hand = ModelPose(model->node_hierarchy, pose).At(kHand).position;
  EXPECT_NEAR(glm::distance(hand, to), 0.0f, 5e-3f);
}

WIESEL_TEST(ReachWorksInsideScaledSkeletons) {
  for (float scale : {0.01f, 100.0f}) {
    auto model = MakeArm(scale);
    LocalPose rest = RestPose(model->node_hierarchy);
    LocalPose pose = rest;
    glm::vec3 to(0.3f, 1.2f, 0.2f);
    std::vector<ReachTarget> targets = {{"Hand", to, Turn(80.0f, kX), 1.0f}};
    auto number = [](const std::string&, float fallback) {
      return fallback;
    };
    ApplyConstraints(model->node_hierarchy, rest, nullptr, number, targets,
                     pose);
    std::vector<glm::mat4> nodes;
    ToModelSpace(model->node_hierarchy, pose, nodes);
    EXPECT_NEAR(glm::distance(glm::vec3(nodes[kHand][3]), to), 0.0f, 2e-3f);
  }
}

// --- Bounds ---

WIESEL_TEST(BoundsHoldABoneThatGrows) {
  auto model = MakeArm();
  auto mesh = std::make_shared<Mesh>();
  Vertex3D vertex{};
  vertex.ppos = {0.2f, 0.0f, 0.0f};
  vertex.bone_indices[0] = kHand;
  vertex.bone_weights[0] = 1.0f;
  mesh->vertices.push_back(vertex);
  model->meshes.push_back(mesh);
  SkeletalAnimRuntime rig;
  rig.BuildRestPose(*model);
  rig.animated[kHand].scale = glm::vec3(3.0f);
  rig.FinishPose(*model, nullptr, glm::mat4(1.0f));
  glm::vec3 at(rig.bone_matrices[kHand] * glm::vec4(vertex.ppos, 1.0f));
  EXPECT_TRUE(at.x <= rig.pose_bounds.max.x + 1e-4f);
}

// --- Additive ---

WIESEL_TEST(AdditiveMotionFromNoSizeGivesNumbers) {
  auto model = MakeArm();
  Shelf shelf;
  auto clip = std::make_shared<AnimClipAssetData>();
  clip->duration = 30.0f;
  clip->ticks_per_second = 30.0f;
  AnimationChannel channel;
  channel.node_name = "Hand";
  channel.scale_keys = {{0.0f, glm::vec3(0.0f)}, {30.0f, glm::vec3(1.0f)}};
  clip->bone_channels = {channel};
  auto controller = std::make_shared<AnimationController>();
  AnimationLayer layer;
  layer.mode = LayerMode::Additive;
  layer.default_state = "A";
  layer.states = {State("A", shelf.Add(clip))};
  controller->layers = {layer};
  AnimationPlayer player;
  player.SetController(controller);
  LocalPose pose = Step(player, shelf, model);
  EXPECT_TRUE(std::isfinite(pose[kHand].scale.x));
}

// --- Another controller ---

WIESEL_TEST(AnotherControllerBringsItsOwnDefaults) {
  auto first = std::make_shared<AnimationController>();
  first->parameters["pace"] = AnimParam::MakeFloat(1.0f);
  auto second = std::make_shared<AnimationController>();
  second->parameters["pace"] = AnimParam::MakeFloat(2.0f);
  AnimationPlayer player;
  player.SetController(first);
  player.SetController(second);
  EXPECT_NEAR(player.GetFloat("pace"), 2.0f, 1e-5f);
}

WIESEL_TEST(ClipsOfTheOldControllerAreNotListed) {
  auto model = MakeArm();
  Shelf shelf;
  auto make = [&](int points) {
    auto controller = std::make_shared<AnimationController>();
    AnimationLayer layer;
    layer.name = "Base";
    layer.default_state = "Move";
    AnimationState state;
    state.name = "Move";
    state.motion.kind = MotionKind::Line;
    state.motion.parameter_x = "x";
    for (int i = 0; i < points; i++) {
      MotionPoint point;
      point.at.x = static_cast<float>(i);
      point.clip = shelf.Add(TurnClip(0, 10));
      state.motion.points.push_back(point);
    }
    layer.states = {state};
    controller->layers = {layer};
    return controller;
  };
  AnimationPlayer player;
  player.SetController(make(4));
  player.SetFloat("x", 2.5f);
  Step(player, shelf, model);
  EXPECT_TRUE(player.PlayingClips().size() == 2);
  player.SetController(make(1));
  // Paused, so nothing advances.
  EXPECT_TRUE(player.PlayingClips().empty());
}

WIESEL_TEST(StateSurvivesAControllerThatIsLoadedAgain) {
  auto model = MakeArm();
  Shelf shelf;
  auto controller = std::make_shared<AnimationController>();
  AnimationLayer layer;
  layer.default_state = "A";
  layer.states = {State("A", shelf.Add(TurnClip(0, 0))),
                  State("B", shelf.Add(TurnClip(40, 40)))};
  controller->layers = {layer};
  AnimationPlayer player;
  player.SetController(controller);
  player.Play("B");
  Step(player, shelf, model);
  player.SetController(nullptr);
  player.SetController(std::make_shared<AnimationController>(*controller));
  EXPECT_TRUE(player.CurrentState() == "B");
}

// --- Property curves ---

namespace {
struct AnimatedEmitter {
  Assets assets;
  Scene scene;
  Entity entity;
  AnimationSystem system;

  AnimatedEmitter(bool loop, float weight) {
    InitializeReflection();
    auto clip = std::make_shared<AnimClipAssetData>();
    clip->duration = 30.0f;
    clip->ticks_per_second = 30.0f;
    clip->loop = loop;
    PropertyCurve curve;
    curve.target_component = "ParticleEmitterComponent";
    curve.target_field = "rate_scale";
    curve.float_keys = {{0.0f, 5.0f}, {30.0f, 6.0f}};
    clip->property_curves = {curve};
    auto controller = std::make_shared<AnimationController>();
    AnimationLayer layer;
    layer.weight = weight;
    layer.default_state = "A";
    layer.states = {State("A", assets.Add(AssetType::AnimClip, clip))};
    controller->layers = {layer};
    entity = scene.CreateEntity("e");
    entity.AddComponent<ParticleEmitterComponent>();
    entity.AddComponent<AnimatorComponent>().controller_handle =
        assets.Add(AssetType::AnimController, controller);
  }

  float& Rate() {
    return entity.GetComponent<ParticleEmitterComponent>().rate_scale;
  }
};
}  // namespace

WIESEL_TEST(PropertyMotionSetsItsProperty) {
  AnimatedEmitter t(true, 1.0f);
  t.system.Update(t.scene, kStep);
  EXPECT_NEAR(t.Rate(), 5.0f, 0.1f);
}

WIESEL_TEST(ALayerWithoutWeightSetsNoProperties) {
  AnimatedEmitter t(true, 0.0f);
  t.system.Update(t.scene, kStep);
  EXPECT_NEAR(t.Rate(), 1.0f, 1e-4f);
}

WIESEL_TEST(AnEndedPropertyMotionLetsGo) {
  AnimatedEmitter t(false, 1.0f);
  for (int i = 0; i < 90; i++) {
    t.system.Update(t.scene, kStep);
  }
  t.Rate() = 1.0f;
  t.system.Update(t.scene, kStep);
  EXPECT_NEAR(t.Rate(), 1.0f, 1e-4f);
}

// --- Transition curves ---

WIESEL_TEST(TransitionCurvesFallWithoutOvershoot) {
  for (float distance : {0.001f, 0.3f, 5.0f}) {
    for (float speed : {-200.0f, -20.0f, -2.0f, 0.0f, 3.0f}) {
      for (float duration : {0.05f, 0.3f, 2.0f}) {
        LocalPose to(1);
        LocalPose was(1);
        LocalPose before(1);
        was[0].position.x = distance;
        before[0].position.x = distance - speed * kStep;
        PoseTransition transition;
        transition.Start(was, before, kStep, to, duration);
        float last = distance;
        for (int i = 0; i < 300; i++) {
          LocalPose pose = to;
          transition.Apply(pose, duration / 290.0f);
          float now = pose[0].position.x;
          EXPECT_TRUE(now <= last + 1e-4f * std::max(1.0f, distance));
          EXPECT_TRUE(now >= -1e-3f * std::max(1.0f, distance));
          last = now;
        }
        EXPECT_NEAR(last, 0.0f, 1e-5f);
      }
    }
  }
}

WIESEL_TEST(FourClipsBlendToTheirMean) {
  auto model = MakeArm();
  Shelf shelf;
  auto controller = std::make_shared<AnimationController>();
  AnimationLayer layer;
  layer.default_state = "Mix";
  AnimationState state;
  state.name = "Mix";
  state.motion.kind = MotionKind::Plane;
  state.motion.parameter_x = "x";
  state.motion.parameter_y = "y";
  float angles[] = {-60.0f, 0.0f, 40.0f, 100.0f};
  glm::vec2 at[] = {{-1, -1}, {1, -1}, {-1, 1}, {1, 1}};
  for (int i = 0; i < 4; i++) {
    MotionPoint point;
    point.at = at[i];
    point.clip = shelf.Add(TurnClip(angles[i], angles[i]));
    state.motion.points.push_back(point);
  }
  layer.states = {state};
  controller->layers = {layer};
  AnimationPlayer player;
  player.SetController(controller);
  EXPECT_NEAR(ArmAngle(Step(player, shelf, model)), 20.0f, 0.5f);
}

WIESEL_TEST(AttachmentUnderAnAttachmentIsNotLate) {
  RigScene s(MakeArm());
  Entity guard = s.scene.CreateEntity("guard");
  s.scene.LinkEntities(s.rig.handle(), guard.handle(), false);
  guard.AddComponent<BoneAttachmentComponent>().bone = "Arm";
  Entity glove = s.scene.CreateEntity("glove");
  s.scene.LinkEntities(guard.handle(), glove.handle(), false);
  glove.AddComponent<BoneAttachmentComponent>().bone = "Hand";
  float worst = 0.0f;
  for (int i = 0; i < 30; i++) {
    s.Skel().animated[kArm].rotation = Turn(i * 10.0f, kZ);
    s.Skel().pose_dirty = true;
    s.system.Update(s.scene, kStep);
    glm::vec3 hand(s.Skel().node_transforms[kHand][3]);
    glm::vec3 at(s.scene.GetWorldMatrix(glove.handle())[3]);
    if (i > 1) {
      worst = std::max(worst, glm::distance(hand, at));
    }
  }
  EXPECT_LT(worst, 1e-3f);
}

WIESEL_TEST(AttachmentFollowsWithoutLagInTheUsualCase) {
  RigScene s(MakeArm(0.01f));
  s.rig.GetComponent<TransformComponent>().SetRotation({13.0f, 57.0f, 21.0f});
  Entity gun = s.scene.CreateEntity("gun");
  s.scene.LinkEntities(s.rig.handle(), gun.handle(), false);
  gun.AddComponent<BoneAttachmentComponent>().bone = "Hand";
  Entity muzzle = s.scene.CreateEntity("muzzle");
  s.scene.LinkEntities(gun.handle(), muzzle.handle(), false);
  muzzle.GetComponent<TransformComponent>().SetPosition(0.0f, 0.0f, 0.5f);
  TransformSystem transforms;
  float worst = 0.0f;
  for (int i = 0; i < 30; i++) {
    s.Skel().animated[kArm].rotation = Turn(i * 10.0f, kZ);
    s.Skel().pose_dirty = true;
    s.rig.GetComponent<TransformComponent>().SetPosition(i * 1.0f, 0.0f, 0.0f);
    transforms.Update(s.scene, kStep);
    s.system.Update(s.scene, kStep);
    transforms.Update(s.scene, kStep);
    glm::mat4 hand = s.scene.GetWorldMatrix(s.rig.handle()) *
                     s.Skel().node_transforms[kHand];
    glm::vec3 want =
        glm::vec3(hand[3]) + glm::normalize(glm::vec3(hand[2])) * 0.5f;
    glm::vec3 at = muzzle.GetComponent<TransformComponent>().GetWorldPosition();
    worst = std::max(worst, glm::distance(want, at));
  }
  EXPECT_LT(worst, 1e-3f);
}

WIESEL_TEST(AClipThatDoesNotLoopLeavesFromItsEnd) {
  auto model = MakeArm();
  Shelf shelf;
  auto controller = std::make_shared<AnimationController>();
  AnimationLayer layer;
  layer.default_state = "Punch";
  layer.states = {State("Punch", shelf.Add(TurnClip(0, 90, 1.0f, false))),
                  State("Hold", shelf.Add(TurnClip(90, 90)))};
  AnimationTransition out;
  out.from_state = "Punch";
  out.to_state = "Hold";
  out.blend_duration = 0.2f;
  out.exit_time = 1.0f;
  layer.transitions = {out};
  controller->layers = {layer};
  AnimationPlayer player;
  player.SetController(controller);
  float lowest = 90.0f;
  for (int i = 0; i < 90; i++) {
    float angle = ArmAngle(Step(player, shelf, model));
    if (i >= 50) {
      lowest = std::min(lowest, angle);
    }
  }
  EXPECT_GT(lowest, 70.0f);
}

WIESEL_TEST(AClipThatDoesNotLoopPlaysBackwards) {
  auto model = MakeArm();
  Shelf shelf;
  auto controller = std::make_shared<AnimationController>();
  AnimationLayer layer;
  layer.default_state = "Close";
  layer.states = {State("Close", shelf.Add(TurnClip(0, 90, 1.0f, false)))};
  layer.states[0].speed = -1.0f;
  controller->layers = {layer};
  AnimationPlayer player;
  player.SetController(controller);
  LocalPose pose;
  for (int i = 0; i < 30; i++) {
    pose = Step(player, shelf, model);
  }
  // It began at its end.
  EXPECT_NEAR(ArmAngle(pose), 45.0f, 3.0f);
}

WIESEL_TEST(ASpeedThatWasOnceNaNRecovers) {
  auto model = MakeArm();
  Shelf shelf;
  auto controller = std::make_shared<AnimationController>();
  AnimationLayer layer;
  layer.default_state = "A";
  layer.states = {State("A", shelf.Add(TurnClip(0, 90)))};
  layer.states[0].speed_parameter = "pace";
  controller->layers = {layer};
  AnimationPlayer player;
  player.SetController(controller);
  player.SetFloat("pace", 1.0f);
  Step(player, shelf, model);
  player.SetFloat("pace", std::nanf(""));
  Step(player, shelf, model);
  player.SetFloat("pace", 1.0f);
  LocalPose pose = Step(player, shelf, model);
  EXPECT_TRUE(std::isfinite(player.StateTime()));
  EXPECT_TRUE(std::isfinite(pose[kArm].rotation.w));
}

WIESEL_TEST(ARigInASmallWorldTurnsItsHandToTheTarget) {
  auto model = MakeArm();
  SkeletalAnimRuntime rig;
  rig.BuildRestPose(*model);
  for (float size : {1.0f, 0.004f}) {
    glm::mat4 world = glm::mat4_cast(Turn(90.0f, {0.0f, 1.0f, 0.0f})) *
                      glm::scale(glm::mat4(1.0f), glm::vec3(size));
    glm::vec3 to(world * glm::vec4(0.3f, 1.2f, 0.2f, 1.0f));
    glm::quat turned = Turn(30.0f, kX);
    rig.SetReachTarget({"Hand", to, turned, 1.0f});
    rig.FinishPose(*model, nullptr, world);
    glm::mat3 hand(world * rig.node_transforms[kHand]);
    for (int i = 0; i < 3; i++) {
      hand[i] = glm::normalize(hand[i]);
    }
    float off = Apart(glm::quat_cast(hand), turned);
    EXPECT_NEAR(off, 0.0f, 0.5f);
  }
}

// Masks, constraints and attachments name bones like clips do.
WIESEL_TEST(BonesAreFoundWithoutThePrefixOfTheirTool) {
  NodeHierarchy hierarchy;
  for (const char* name : {"mixamorig:LeftArm", "Hand_L", "hand.l"}) {
    NodeInfo node;
    node.name = name;
    hierarchy.node_name_to_index[name] =
        static_cast<int32_t>(hierarchy.nodes.size());
    hierarchy.nodes.push_back(node);
  }
  hierarchy.IndexPlainNames();
  EXPECT_TRUE(hierarchy.FindNode("LeftArm") == 0);
  EXPECT_TRUE(hierarchy.FindNode("left_arm") == 0);
  EXPECT_TRUE(hierarchy.FindNode("hand.l") == 2);
  // Two could be meant.
  EXPECT_TRUE(hierarchy.FindNode("HandL") == -1);
  EXPECT_TRUE(hierarchy.FindNode("RightArm") == -1);
}
