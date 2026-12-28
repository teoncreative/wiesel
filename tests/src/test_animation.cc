//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include <nlohmann/json.hpp>

#include "animation/w_animation_clip_asset.h"
#include "animation/w_animation_controller_serializer.h"
#include "animation/w_animation_player.h"
#include "math/w_math.h"
#include "rendering/w_mesh.h"
#include "scene/w_components.h"
#include "w_test.h"

using namespace wiesel;

namespace {

glm::quat Turn(float degrees, glm::vec3 axis) {
  return glm::angleAxis(glm::radians(degrees), glm::normalize(axis));
}

const glm::vec3 kX = {1.0f, 0.0f, 0.0f};
const glm::vec3 kY = {0.0f, 1.0f, 0.0f};
const glm::vec3 kZ = {0.0f, 0.0f, 1.0f};

struct TestBone {
  const char* name;
  int32_t parent;
  glm::vec3 at;  // in the space of the model
};

// A little person: hips a unit high, one leg, a chest and one arm that is
// held out to the side.
const std::vector<TestBone> kPerson = {
    {"Hips", -1, {0.0f, 1.0f, 0.0f}},     {"UpLeg", 0, {0.0f, 1.0f, 0.0f}},
    {"Leg", 1, {0.0f, 0.55f, 0.02f}},     {"Foot", 2, {0.0f, 0.1f, 0.0f}},
    {"Chest", 0, {0.0f, 1.4f, 0.0f}},     {"Arm", 4, {0.2f, 1.4f, 0.0f}},
    {"ForeArm", 5, {0.5f, 1.4f, -0.02f}}, {"Hand", 6, {0.8f, 1.4f, 0.0f}},
    {"Weapon", 4, {0.3f, 1.2f, 0.4f}}};

enum { kHips, kUpLeg, kLeg, kFoot, kChest, kArm, kForeArm, kHand, kWeapon };

// `axes` turns every bone in the model without moving its joint, as another
// program would have built the same rig.
std::shared_ptr<Model> MakePerson(float size = 1.0f,
                                  glm::quat axes = glm::quat(1.0f, 0.0f, 0.0f,
                                                             0.0f),
                                  const std::string& prefix = "") {
  auto model = std::make_shared<Model>();
  NodeHierarchy& hierarchy = model->node_hierarchy;
  for (size_t i = 0; i < kPerson.size(); i++) {
    const TestBone& bone = kPerson[i];
    NodeInfo node;
    node.name = prefix + bone.name;
    node.parent_index = bone.parent;
    node.bone_index = static_cast<int32_t>(i);
    NodeTransform local;
    if (bone.parent < 0) {
      local.position = bone.at * size;
      local.rotation = axes;
    } else {
      local.position =
          glm::conjugate(axes) * ((bone.at - kPerson[bone.parent].at) * size);
    }
    node.local_transform = local.ToMatrix();
    hierarchy.node_name_to_index[node.name] = static_cast<int32_t>(i);
    hierarchy.nodes.push_back(node);
    model->skeleton.bones.push_back({node.name, bone.parent, glm::mat4(1.0f)});
  }
  hierarchy.IndexPlainNames();
  return model;
}

std::vector<glm::mat4> Placed(const Model& model, const LocalPose& pose) {
  std::vector<glm::mat4> nodes;
  ToModelSpace(model.node_hierarchy, pose, nodes);
  return nodes;
}

glm::vec3 At(const std::vector<glm::mat4>& nodes, int node) {
  return glm::vec3(nodes[node][3]);
}

// The angle between two turns in degrees.
float Apart(const glm::quat& a, const glm::quat& b) {
  float cosine = std::min(1.0f, std::abs(glm::dot(a, b)));
  return glm::degrees(2.0f * std::acos(cosine));
}

// A second long, turns one node from one angle to another around an axis.
std::shared_ptr<AnimClipAssetData> MakeTurnClip(const std::string& node,
                                                float from, float to,
                                                glm::vec3 axis,
                                                float seconds = 1.0f) {
  auto clip = std::make_shared<AnimClipAssetData>();
  clip->duration = 30.0f * seconds;
  clip->ticks_per_second = 30.0f;
  AnimationChannel channel;
  channel.node_name = node;
  channel.rotation_keys = {{0.0f, Turn(from, axis)},
                           {clip->duration, Turn(to, axis)}};
  clip->bone_channels.push_back(channel);
  return clip;
}

// Hands clips to a player under handles.
struct ClipShelf {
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

AnimationState ClipState(const std::string& name, AssetHandle clip) {
  AnimationState state;
  state.name = name;
  state.motion.points.push_back({clip});
  return state;
}

AnimationTransition Go(const std::string& from, const std::string& to,
                       float blend = 0.0f) {
  AnimationTransition transition;
  transition.from_state = from;
  transition.to_state = to;
  transition.blend_duration = blend;
  return transition;
}

// Plays on for a while and returns the pose at the end.
LocalPose Play(AnimationPlayer& player, ClipShelf& shelf,
               const std::shared_ptr<Model>& model, float seconds,
               float step = 1.0f / 60.0f) {
  LocalPose pose;
  int steps = std::max(1, static_cast<int>(std::lround(seconds / step)));
  for (int i = 0; i < steps; i++) {
    player.Advance(seconds > 0.0f ? step : 0.0f, shelf.Source());
    pose = RestPose(model->node_hierarchy);
    player.Evaluate(model, pose);
  }
  return pose;
}

float Sum(const std::vector<float>& weights) {
  float sum = 0.0f;
  for (float weight : weights) {
    sum += weight;
  }
  return sum;
}

Motion PointsAt(MotionKind kind, std::vector<glm::vec2> places) {
  Motion motion;
  motion.kind = kind;
  for (const glm::vec2& place : places) {
    MotionPoint point;
    point.at = place;
    motion.points.push_back(point);
  }
  return motion;
}

}  // namespace

// --- Blend weights ---

WIESEL_TEST(LineBlendsTheTwoPointsAroundTheParameter) {
  // Not in order on purpose.
  Motion motion =
      PointsAt(MotionKind::Line, {{4.0f, 0.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}});
  std::vector<float> weights = BlendWeights(motion, {2.5f, 0.0f});
  EXPECT_NEAR(weights[0], 0.5f, 1e-5f);
  EXPECT_NEAR(weights[1], 0.0f, 1e-5f);
  EXPECT_NEAR(weights[2], 0.5f, 1e-5f);
  // Past the ends the last one plays alone, on a point only that point.
  EXPECT_NEAR(BlendWeights(motion, {9.0f, 0.0f})[0], 1.0f, 1e-5f);
  EXPECT_NEAR(BlendWeights(motion, {-9.0f, 0.0f})[1], 1.0f, 1e-5f);
  EXPECT_NEAR(BlendWeights(motion, {1.0f, 0.0f})[2], 1.0f, 1e-5f);
}

WIESEL_TEST(PlanesGiveEachPointItselfAndBlendInBetween) {
  std::vector<glm::vec2> places = {
      {0.0f, 0.0f}, {0.0f, 2.0f}, {0.0f, -1.5f}, {2.0f, 0.0f}, {-2.0f, 0.0f}};
  for (MotionKind kind : {MotionKind::Plane, MotionKind::Directions}) {
    Motion motion = PointsAt(kind, places);
    for (size_t i = 0; i < places.size(); i++) {
      EXPECT_NEAR(BlendWeights(motion, places[i])[i], 1.0f, 1e-4f);
    }
    // Weights add up and move without jumps wherever the input goes.
    std::vector<float> last;
    for (int step = 0; step <= 720; step++) {
      float angle = glm::radians(static_cast<float>(step));
      float speed = 1.0f + std::sin(angle * 0.5f);
      std::vector<float> weights = BlendWeights(
          motion, {speed * std::sin(angle), speed * std::cos(angle)});
      EXPECT_NEAR(Sum(weights), 1.0f, 1e-4f);
      for (size_t i = 0; i < last.size(); i++) {
        EXPECT_NEAR(weights[i], last[i], 0.06f);
      }
      last = weights;
    }
  }
  // Half way between forward and right both count the same.
  Motion motion = PointsAt(MotionKind::Directions, places);
  std::vector<float> weights = BlendWeights(motion, {1.42f, 1.42f});
  EXPECT_NEAR(weights[1], weights[3], 0.02f);
  EXPECT_TRUE(weights[1] > 0.4f);
}

// --- Clips on other models ---

WIESEL_TEST(ClipMovesOnlyTheNodesItHasKeysFor) {
  auto person = MakePerson();
  LocalPose rest = RestPose(person->node_hierarchy);
  ClipBinding binding =
      BindClip(MakeTurnClip("Arm", 0.0f, 90.0f, kZ), person->node_hierarchy);
  LocalPose pose = rest;
  SampleClip(binding, 15.0f, pose);
  EXPECT_NEAR(Apart(pose[kArm].rotation, Turn(45.0f, kZ)), 0.0f, 0.1f);
  // The place of the arm has no keys, so it stays.
  EXPECT_NEAR(glm::distance(pose[kArm].position, rest[kArm].position), 0.0f,
              1e-5f);
  EXPECT_NEAR(Apart(pose[kLeg].rotation, rest[kLeg].rotation), 0.0f, 1e-3f);
  // Before the start and after the end the pose holds.
  SampleClip(binding, -5.0f, pose);
  EXPECT_NEAR(Apart(pose[kArm].rotation, Turn(0.0f, kZ)), 0.0f, 0.1f);
  SampleClip(binding, 99.0f, pose);
  EXPECT_NEAR(Apart(pose[kArm].rotation, Turn(90.0f, kZ)), 0.0f, 0.1f);
}

// The motion of one skeleton on another with other names, bone axes and
// twice the size: every bone points the same way, and the hips move twice as
// far.
WIESEL_TEST(ClipIsCarriedOverToAnotherSkeleton) {
  auto person = MakePerson();
  auto clip = std::make_shared<AnimClipAssetData>();
  clip->duration = 1.0f;
  LocalPose source = RestPose(person->node_hierarchy);
  source[kHips].position += glm::vec3(0.1f, -0.2f, 0.3f);
  source[kHips].rotation = Turn(20.0f, {0.2f, 1.0f, 0.1f});
  source[kUpLeg].rotation = Turn(-50.0f, kX);
  source[kLeg].rotation = Turn(70.0f, kX);
  source[kChest].rotation = Turn(15.0f, {1.0f, 0.4f, 0.0f});
  source[kArm].rotation = Turn(60.0f, {0.0f, 0.3f, 1.0f});
  source[kForeArm].rotation = Turn(80.0f, kY);
  for (int node = 0; node <= kHand; node++) {
    AnimationChannel channel;
    channel.node_name = kPerson[node].name;
    channel.position_keys = {{0.0f, source[node].position}};
    channel.rotation_keys = {{0.0f, source[node].rotation}};
    channel.scale_keys = {{0.0f, source[node].scale}};
    clip->bone_channels.push_back(channel);
  }
  RememberRest(clip->bone_channels, person->node_hierarchy);

  auto giant = MakePerson(2.0f, Turn(75.0f, {1.0f, 2.0f, -0.5f}), "mixamorig:");
  LocalPose rest = RestPose(giant->node_hierarchy);
  LocalPose pose = rest;
  ClipBinding binding = BindClip(clip, giant->node_hierarchy);
  EXPECT_TRUE(binding.tracks.size() == clip->bone_channels.size());
  SampleClip(binding, 0.0f, pose);

  std::vector<glm::mat4> expected = Placed(*person, source);
  std::vector<glm::mat4> got = Placed(*giant, pose);
  for (int node = 0; node <= kHand; node++) {
    EXPECT_NEAR(glm::distance(At(got, node), 2.0f * At(expected, node)), 0.0f,
                1e-3f);
  }

  // On the model it was made for nothing is changed.
  LocalPose own = RestPose(person->node_hierarchy);
  SampleClip(BindClip(clip, person->node_hierarchy), 0.0f, own);
  for (int node = 0; node <= kHand; node++) {
    EXPECT_NEAR(Apart(own[node].rotation, source[node].rotation), 0.0f, 0.1f);
  }
}

// As files with motions come: the nodes stand in a frame of the motion, only
// the bind matrices know the neutral stance, the model faces sideways, and a
// bone that never moves has no channel.
WIESEL_TEST(ClipIsCarriedOverFromTheBindPoseOfItsFile) {
  auto person = MakePerson();
  LocalPose posed = RestPose(person->node_hierarchy);
  posed[kHips].position += glm::vec3(0.0f, -0.1f, 0.2f);
  posed[kChest].rotation = Turn(20.0f, kX);
  posed[kArm].rotation = Turn(70.0f, kZ);
  posed[kForeArm].rotation = Turn(-50.0f, kY);
  std::vector<glm::mat4> expected = Placed(*person, posed);

  auto file = std::make_shared<Model>();
  NodeInfo root;
  root.name = "Armature";
  root.local_transform = glm::mat4_cast(Turn(90.0f, kY));
  file->node_hierarchy.nodes.push_back(root);
  file->node_hierarchy.node_name_to_index[root.name] = 0;
  auto clip = std::make_shared<AnimClipAssetData>();
  clip->duration = 1.0f;
  for (size_t i = 0; i < kPerson.size(); i++) {
    NodeInfo node = person->node_hierarchy.nodes[i];
    node.parent_index++;
    node.local_transform = posed[i].ToMatrix();
    file->node_hierarchy.nodes.push_back(node);
    file->node_hierarchy.node_name_to_index[node.name] =
        static_cast<int32_t>(i) + 1;
    file->skeleton.bones.push_back(
        {node.name, kPerson[i].parent,
         glm::inverse(glm::translate(glm::mat4(1.0f), kPerson[i].at))});
    if (i != kForeArm) {
      AnimationChannel channel;
      channel.node_name = node.name;
      channel.position_keys = {{0.0f, posed[i].position}};
      channel.rotation_keys = {{0.0f, posed[i].rotation}};
      clip->bone_channels.push_back(channel);
    }
  }
  auto mesh = std::make_shared<Mesh>();
  mesh->node_index = 0;
  file->meshes.push_back(mesh);
  UseBindPoseAsReference(*file);
  RememberRest(clip->bone_channels, file->node_hierarchy);
  EXPECT_TRUE(clip->bone_channels.size() == kPerson.size());

  for (float size : {1.0f, 1.5f}) {
    auto other = MakePerson(size, Turn(40.0f, {0.3f, 1.0f, 0.0f}));
    LocalPose pose = RestPose(other->node_hierarchy);
    SampleClip(BindClip(clip, other->node_hierarchy), 0.0f, pose);
    std::vector<glm::mat4> got = Placed(*other, pose);
    for (int node = 0; node <= kHand; node++) {
      EXPECT_NEAR(glm::distance(At(got, node), size * At(expected, node)), 0.0f,
                  2e-3f);
    }
  }
}

// --- State machines ---

WIESEL_TEST(PlayerBlendsInTheSpaceOfTheParentSoBonesKeepTheirLength) {
  auto person = MakePerson();
  ClipShelf shelf;
  auto controller = std::make_shared<AnimationController>();
  AnimationLayer layer;
  layer.default_state = "Mix";
  AnimationState state;
  state.name = "Mix";
  state.motion = PointsAt(MotionKind::Line, {{0.0f, 0.0f}, {1.0f, 0.0f}});
  state.motion.parameter_x = "blend";
  state.motion.points[0].clip = shelf.Add(MakeTurnClip("Arm", 0, 0, kZ));
  state.motion.points[1].clip = shelf.Add(MakeTurnClip("Arm", 160, 160, kZ));
  layer.states.push_back(state);
  controller->layers.push_back(layer);
  AnimationPlayer player;
  player.SetController(controller);
  player.SetFloat("blend", 0.5f);
  LocalPose pose = Play(player, shelf, person, 0.1f);
  EXPECT_NEAR(Apart(pose[kArm].rotation, Turn(80.0f, kZ)), 0.0f, 0.2f);
  std::vector<glm::mat4> nodes = Placed(*person, pose);
  EXPECT_NEAR(glm::distance(At(nodes, kArm), At(nodes, kHand)), 0.6f, 1e-3f);
}

WIESEL_TEST(TransitionsWaitForTheirConditionsAndForTheEndOfAMotion) {
  auto person = MakePerson();
  ClipShelf shelf;
  auto controller = std::make_shared<AnimationController>();
  AnimationLayer layer;
  layer.default_state = "Stand";
  auto once = MakeTurnClip("Arm", 0.0f, 90.0f, kZ, 0.5f);
  once->loop = false;
  layer.states = {ClipState("Stand", shelf.Add(MakeTurnClip("Arm", 0, 0, kZ))),
                  ClipState("Wave", shelf.Add(once))};
  AnimationTransition wave = Go("", "Wave");
  wave.conditions = {TransitionCondition::Trigger("wave")};
  AnimationTransition back = Go("Wave", "Stand");
  back.exit_time = 1.0f;
  layer.transitions = {wave, back};
  controller->layers.push_back(layer);
  AnimationPlayer player;
  // Set before there is a controller, and kept.
  player.SetTrigger("wave");
  player.SetController(controller);

  LocalPose pose = Play(player, shelf, person, 0.25f);
  EXPECT_TRUE(player.CurrentState() == "Wave");
  EXPECT_TRUE(!player.GetBool("wave"));
  EXPECT_NEAR(Apart(pose[kArm].rotation, Turn(45.0f, kZ)), 0.0f, 1.0f);
  // The trigger starts the state over from within itself.
  player.SetTrigger("wave");
  pose = Play(player, shelf, person, 1.0f / 60.0f);
  EXPECT_TRUE(player.CurrentState() == "Wave");
  EXPECT_LT(Apart(pose[kArm].rotation, Turn(0.0f, kZ)), 5.0f);
  Play(player, shelf, person, 0.4f);
  EXPECT_TRUE(player.CurrentState() == "Wave");
  Play(player, shelf, person, 0.2f);
  EXPECT_TRUE(player.CurrentState() == "Stand");
}

WIESEL_TEST(ATriggerReachesEveryLayer) {
  auto person = MakePerson();
  ClipShelf shelf;
  AssetHandle clip = shelf.Add(MakeTurnClip("Arm", 0, 0, kZ));
  auto controller = std::make_shared<AnimationController>();
  for (const char* name : {"Body", "Arms"}) {
    AnimationLayer layer;
    layer.name = name;
    layer.default_state = "A";
    layer.states = {ClipState("A", clip), ClipState("B", clip)};
    layer.transitions = {Go("A", "B")};
    layer.transitions[0].conditions = {TransitionCondition::Trigger("go")};
    controller->layers.push_back(layer);
  }
  AnimationPlayer player;
  player.SetController(controller);
  Play(player, shelf, person, 0.1f);
  player.SetTrigger("go");
  Play(player, shelf, person, 1.0f / 60.0f);
  EXPECT_TRUE(player.CurrentState(0) == "B");
  EXPECT_TRUE(player.CurrentState(1) == "B");
  player.Play("A", 0.0f, "Arms");
  EXPECT_TRUE(player.CurrentState(0) == "B");
  EXPECT_TRUE(player.CurrentState(1) == "A");
}

// Walking and running steps have different lengths. Blended they go through
// their loops together, while standing keeps its own time.
WIESEL_TEST(BlendedStepsStayInStep) {
  auto person = MakePerson();
  ClipShelf shelf;
  auto controller = std::make_shared<AnimationController>();
  AnimationLayer layer;
  layer.default_state = "Move";
  AnimationState state;
  state.name = "Move";
  state.speed_parameter = "pace";
  state.motion =
      PointsAt(MotionKind::Line, {{0.0f, 0.0f}, {1.0f, 0.0f}, {2.0f, 0.0f}});
  state.motion.parameter_x = "speed";
  state.motion.points[0].clip = shelf.Add(MakeTurnClip("Arm", 0, 0, kZ, 4.0f));
  state.motion.points[0].own_time = true;
  state.motion.points[1].clip = shelf.Add(MakeTurnClip("Arm", 0, 9, kZ, 1.0f));
  state.motion.points[2].clip = shelf.Add(MakeTurnClip("Arm", 0, 9, kZ, 0.5f));
  layer.states.push_back(state);
  layer.states.push_back(state);
  layer.states[1].name = "Limp";
  AnimationTransition limp = Go("Move", "Limp");
  limp.keep_time = true;
  limp.conditions = {TransitionCondition::BoolEquals("hurt", true)};
  layer.transitions = {limp};
  controller->layers.push_back(layer);
  AnimationPlayer player;
  player.SetController(controller);
  player.SetFloat("speed", 1.5f);
  Play(player, shelf, person, 0.4f);
  std::vector<AnimationPlayer::Playing> playing = player.PlayingClips();
  EXPECT_TRUE(playing.size() == 2);
  float phase = playing[0].time / playing[0].clip->duration;
  EXPECT_NEAR(playing[1].time / playing[1].clip->duration, phase, 1e-4f);
  // Half of one and half of two rounds a second.
  EXPECT_NEAR(phase, 0.6f, 0.01f);

  // Another way to walk goes on with the same foot.
  player.SetBool("hurt", true);
  Play(player, shelf, person, 1.0f / 60.0f);
  EXPECT_TRUE(player.CurrentState() == "Limp");
  EXPECT_NEAR(
      player.PlayingClips()[0].time / player.PlayingClips()[0].clip->duration,
      phase + 1.5f / 60.0f, 0.01f);

  // A faster pace is for the steps alone.
  player.SetFloat("speed", 0.5f);
  player.SetFloat("pace", 1.4f);
  Play(player, shelf, person, 0.5f);
  playing = player.PlayingClips();
  EXPECT_TRUE(playing.size() == 2);
  EXPECT_NEAR(playing[0].time / playing[0].clip->duration,
              (0.4f + 0.5f + 1.0f / 60.0f) / 4.0f, 0.01f);
}

// --- Transitions ---

WIESEL_TEST(TransitionStartsWhereTheRigWasAndNeverJumps) {
  auto person = MakePerson();
  ClipShelf shelf;
  auto controller = std::make_shared<AnimationController>();
  AnimationLayer layer;
  layer.default_state = "Swing";
  layer.states = {
      ClipState("Swing", shelf.Add(MakeTurnClip("Arm", 0.0f, 80.0f, kZ))),
      ClipState("Hold", shelf.Add(MakeTurnClip("Arm", -90.0f, -90.0f, kZ))),
      ClipState("Rest", shelf.Add(MakeTurnClip("Arm", 30.0f, 30.0f, kX)))};
  controller->layers.push_back(layer);
  AnimationPlayer player;
  player.SetController(controller);
  const float step = 1.0f / 60.0f;
  glm::quat last = Play(player, shelf, person, 0.5f)[kArm].rotation;
  // The arm moves at 80 degrees a second. It may brake, but not jump.
  player.Play("Hold", 0.3f);
  float peak = 0.0f;
  float before = 80.0f * step;
  for (int i = 0; i < 9; i++) {
    glm::quat now = Play(player, shelf, person, step)[kArm].rotation;
    float moved = Apart(last, now);
    EXPECT_NEAR(moved, before, 3.5f);
    peak = std::max(peak, moved);
    before = moved;
    last = now;
  }
  EXPECT_TRUE(player.TransitionProgress() < 1.0f);
  // Cut short half way by the next one.
  player.Play("Rest", 0.3f);
  for (int i = 0; i < 20; i++) {
    glm::quat now = Play(player, shelf, person, step)[kArm].rotation;
    EXPECT_LT(Apart(last, now), peak * 1.6f + 1.0f);
    last = now;
  }
  EXPECT_NEAR(player.TransitionProgress(), 1.0f, 1e-5f);
  EXPECT_NEAR(Apart(last, Turn(30.0f, kX)), 0.0f, 0.1f);
}

// --- Layers ---

WIESEL_TEST(LayerMovesOnlyTheBonesOfItsMask) {
  auto person = MakePerson();
  ClipShelf shelf;
  auto walk = MakeTurnClip("Leg", 40, 40, kX);
  walk->bone_channels.push_back(
      MakeTurnClip("Arm", 10, 10, kZ)->bone_channels[0]);
  auto aim = MakeTurnClip("Leg", 0, 0, kX);
  aim->bone_channels.push_back(
      MakeTurnClip("Arm", 90, 90, kZ)->bone_channels[0]);
  aim->bone_channels.push_back(
      MakeTurnClip("Hand", 30, 30, kX)->bone_channels[0]);
  auto controller = std::make_shared<AnimationController>();
  AnimationLayer body;
  body.default_state = "Walk";
  body.states = {ClipState("Walk", shelf.Add(walk))};
  AnimationLayer arms;
  arms.default_state = "Aim";
  arms.states = {ClipState("Aim", shelf.Add(aim))};
  arms.mask = {{"Chest", 1.0f}, {"Hand", 0.5f}};
  arms.weight_parameter = "armed";
  controller->layers = {body, arms};
  AnimationPlayer player;
  player.SetController(controller);

  player.SetBool("armed", true);
  LocalPose pose = Play(player, shelf, person, 0.1f);
  EXPECT_NEAR(Apart(pose[kLeg].rotation, Turn(40.0f, kX)), 0.0f, 0.1f);
  EXPECT_NEAR(Apart(pose[kArm].rotation, Turn(90.0f, kZ)), 0.0f, 0.1f);
  EXPECT_NEAR(Apart(pose[kHand].rotation, Turn(15.0f, kX)), 0.0f, 0.1f);

  player.SetFloat("armed", 0.25f);
  pose = Play(player, shelf, person, 0.1f);
  EXPECT_NEAR(Apart(pose[kArm].rotation, Turn(30.0f, kZ)), 0.0f, 0.1f);
  player.SetBool("armed", false);
  pose = Play(player, shelf, person, 0.1f);
  EXPECT_NEAR(Apart(pose[kArm].rotation, Turn(10.0f, kZ)), 0.0f, 0.1f);
}

WIESEL_TEST(ParameterWithAFadeMovesWeightsOverSmoothly) {
  auto person = MakePerson();
  ClipShelf shelf;
  auto controller = std::make_shared<AnimationController>();
  AnimationLayer arms;
  arms.default_state = "Aim";
  arms.states = {ClipState("Aim", shelf.Add(MakeTurnClip("Arm", 90, 90, kZ)))};
  arms.weight_parameter = "armed";
  controller->layers = {arms};
  controller->parameters["armed"] = AnimParam::MakeBool(false);
  controller->parameters["armed"].fade = 0.3f;
  AnimationPlayer player;
  player.SetController(controller);
  Play(player, shelf, person, 0.1f);
  player.SetBool("armed", true);
  // A condition sees it at once, the arm gets there step by step.
  EXPECT_TRUE(player.GetBool("armed"));
  float last = 0.0f;
  for (int i = 0; i < 40; i++) {
    float angle = Apart(
        Play(player, shelf, person, 1.0f / 60.0f)[kArm].rotation, Turn(0, kZ));
    EXPECT_TRUE(angle >= last - 0.05f);
    EXPECT_LT(angle - last, 16.0f);
    last = angle;
  }
  EXPECT_NEAR(last, 90.0f, 0.5f);
}

WIESEL_TEST(LayerInModelSpaceStaysSteadyOverMovingHips) {
  auto person = MakePerson();
  ClipShelf shelf;
  auto controller = std::make_shared<AnimationController>();
  AnimationLayer body;
  body.default_state = "Sway";
  body.states = {
      ClipState("Sway", shelf.Add(MakeTurnClip("Hips", -40.0f, 40.0f, kY)))};
  AnimationLayer arms;
  arms.default_state = "Aim";
  auto aim = MakeTurnClip("Hips", 0, 0, kY);
  aim->bone_channels.push_back(
      MakeTurnClip("Arm", 25, 25, kZ)->bone_channels[0]);
  arms.states = {ClipState("Aim", shelf.Add(aim))};
  arms.mask = {{"Chest", 0.5f}, {"Arm", 1.0f}, {"Weapon", 1.0f}};
  arms.model_space = true;
  controller->layers = {body, arms};
  AnimationPlayer player;
  player.SetController(controller);
  LocalPose pose = Play(player, shelf, person, 0.1f);
  ModelPose placed(person->node_hierarchy, pose);
  EXPECT_NEAR(Apart(placed.At(kHips).rotation, Turn(-32.0f, kY)), 0.0f, 0.2f);
  EXPECT_NEAR(Apart(placed.At(kChest).rotation, Turn(-16.0f, kY)), 0.0f, 0.2f);
  EXPECT_NEAR(Apart(placed.At(kArm).rotation, Turn(25.0f, kZ)), 0.0f, 0.1f);
  EXPECT_NEAR(Apart(placed.At(kWeapon).rotation, Turn(0.0f, kZ)), 0.0f, 0.1f);
}

WIESEL_TEST(AdditiveLayerAddsWhatItsMotionMoves) {
  auto person = MakePerson();
  ClipShelf shelf;
  auto controller = std::make_shared<AnimationController>();
  AnimationLayer body;
  body.default_state = "Aim";
  body.states = {ClipState("Aim", shelf.Add(MakeTurnClip("Arm", 50, 50, kZ)))};
  AnimationLayer kick;
  kick.mode = LayerMode::Additive;
  kick.default_state = "Calm";
  // Starts at 100 degrees, which must not show.
  auto recoil = MakeTurnClip("Arm", 100.0f, 130.0f, kZ);
  recoil->loop = false;
  AnimationState calm;
  calm.name = "Calm";
  kick.states = {calm, ClipState("Kick", shelf.Add(recoil))};
  controller->layers = {body, kick};
  AnimationPlayer player;
  player.SetController(controller);
  LocalPose pose = Play(player, shelf, person, 0.1f);
  EXPECT_NEAR(Apart(pose[kArm].rotation, Turn(50.0f, kZ)), 0.0f, 0.1f);
  player.Play("Kick");
  pose = Play(player, shelf, person, 0.5f);
  EXPECT_NEAR(Apart(pose[kArm].rotation, Turn(65.0f, kZ)), 0.0f, 0.2f);
}

// --- Constraints ---

namespace {

RigConstraint TurnBy(std::vector<BoneWeight> bones, glm::vec3 axis,
                     const std::string& parameter) {
  RigConstraint constraint;
  constraint.settings = TurnConstraint{std::move(bones), axis, parameter, 1.0f};
  return constraint;
}

NumberSource NumbersOf(AnimParams parameters) {
  return [parameters = std::move(parameters)](const std::string& name,
                                              float fallback) {
    return NumberOf(parameters, name, fallback);
  };
}

LocalPose Constrained(const Model& model, const AnimationController& controller,
                      const AnimParams& parameters,
                      std::vector<ReachTarget> targets = {}) {
  LocalPose rest = RestPose(model.node_hierarchy);
  LocalPose pose = rest;
  ApplyConstraints(model.node_hierarchy, rest, &controller,
                   NumbersOf(parameters), targets, pose);
  return pose;
}

}  // namespace

WIESEL_TEST(LegsTurnWhileTheChestKeepsFacingForward) {
  auto person = MakePerson();
  AnimationController controller;
  controller.constraints = {
      TurnBy({{"Hips", 1.0f}, {"Chest", -1.0f}}, kY, "heading")};
  LocalPose pose = Constrained(*person, controller,
                               {{"heading", AnimParam::MakeFloat(70.0f)}});
  ModelPose placed(person->node_hierarchy, pose);
  EXPECT_NEAR(Apart(placed.At(kFoot).rotation, Turn(70.0f, kY)), 0.0f, 0.1f);
  EXPECT_NEAR(Apart(placed.At(kHand).rotation, Turn(0.0f, kY)), 0.0f, 0.1f);
}

WIESEL_TEST(HandReachesANodeAndTurnsWithIt) {
  auto person = MakePerson(1.0f, Turn(35.0f, {1.0f, 1.0f, 0.0f}));
  AnimationController controller;
  RigConstraint hold;
  hold.name = "Hold";
  ReachConstraint reach;
  reach.bone = "Hand";
  reach.target = "Weapon";
  reach.position = {0.05f, 0.1f, 0.0f};
  reach.rotation = {10.0f, 60.0f, -20.0f};
  reach.pole = {0.0f, -1.0f, 0.0f};
  hold.settings = reach;
  controller.constraints = {hold};
  LocalPose pose = Constrained(*person, controller, {});
  ModelPose placed(person->node_hierarchy, pose);
  NodeTransform target = Compose(
      placed.At(kWeapon), {reach.position, math::EulerToQuat(reach.rotation)});
  EXPECT_NEAR(glm::distance(placed.At(kHand).position, target.position), 0.0f,
              1e-3f);
  EXPECT_NEAR(Apart(placed.At(kHand).rotation, target.rotation), 0.0f, 0.1f);
  // The elbow hangs below the line from shoulder to hand.
  glm::vec3 middle =
      0.5f * (placed.At(kArm).position + placed.At(kHand).position);
  EXPECT_LT(placed.At(kForeArm).position.y, middle.y - 0.05f);
  // Bones keep their length.
  EXPECT_NEAR(
      glm::distance(placed.At(kArm).position, placed.At(kForeArm).position),
      glm::length(glm::vec3(0.3f, 0.0f, 0.02f)), 1e-3f);

  // Without weight nothing moves.
  controller.constraints[0].weight_parameter = "armed";
  LocalPose loose =
      Constrained(*person, controller, {{"armed", AnimParam::MakeBool(false)}});
  LocalPose rest = RestPose(person->node_hierarchy);
  EXPECT_NEAR(Apart(loose[kArm].rotation, rest[kArm].rotation), 0.0f, 1e-3f);
}

WIESEL_TEST(ArmStretchesTowardWhatItCannotReach) {
  auto person = MakePerson();
  AnimationController controller;
  LocalPose pose = Constrained(*person, controller, {},
                               {{"Hand", {0.2f, 9.0f, 0.0f}, std::nullopt, 1}});
  std::vector<glm::mat4> nodes = Placed(*person, pose);
  glm::vec3 way = glm::normalize(At(nodes, kHand) - At(nodes, kArm));
  EXPECT_NEAR(way.y, 1.0f, 1e-3f);
  EXPECT_NEAR(glm::distance(At(nodes, kHand), At(nodes, kArm)), 0.6f, 0.01f);
  // Its own shoulder is no direction at all, and still gives a pose.
  pose = Constrained(*person, controller, {},
                     {{"Hand", {0.2f, 1.4f, 0.0f}, std::nullopt, 1.0f}});
  for (const NodeTransform& node : pose) {
    EXPECT_TRUE(!std::isnan(node.rotation.w) && !std::isnan(node.rotation.x));
  }
}

WIESEL_TEST(FeetStayAboveTheGroundAndStepsGetLonger) {
  auto person = MakePerson();
  LocalPose rest = RestPose(person->node_hierarchy);
  AnimationController controller;
  RigConstraint feet;
  feet.settings = FeetConstraint{{"Foot"}, true, "stride", "heading"};
  controller.constraints = {feet};
  LocalPose pose = rest;
  // The hips sink and the leg swings forward.
  pose[kHips].position.y -= 0.15f;
  pose[kUpLeg].rotation = Turn(-25.0f, kX);
  glm::vec3 before = At(Placed(*person, pose), kFoot);
  glm::quat turned = ModelPose(person->node_hierarchy, pose).At(kFoot).rotation;
  ApplyConstraints(person->node_hierarchy, rest, &controller,
                   NumbersOf({{"stride", AnimParam::MakeFloat(1.2f)}}), {},
                   pose);
  ModelPose placed(person->node_hierarchy, pose);
  EXPECT_NEAR(placed.At(kFoot).position.z, before.z * 1.2f, 1e-3f);
  EXPECT_TRUE(placed.At(kFoot).position.y >= 0.1f - 1e-3f);
  EXPECT_NEAR(Apart(placed.At(kFoot).rotation, turned), 0.0f, 0.1f);
}

// A script gives targets in the world, wherever the rig stands.
WIESEL_TEST(ReachTargetOfAScriptIsInTheWorld) {
  auto person = MakePerson();
  SkeletalAnimRuntime rig;
  rig.BuildRestPose(*person);
  glm::mat4 world = glm::translate(glm::mat4(1.0f), {5.0f, 1.0f, -3.0f}) *
                    glm::mat4_cast(Turn(120.0f, kY)) *
                    glm::scale(glm::mat4(1.0f), glm::vec3(1.5f));
  glm::vec3 target(world * glm::vec4(0.3f, 1.1f, 0.35f, 1.0f));
  glm::quat turned = Turn(40.0f, {1.0f, 0.5f, 0.0f});
  rig.SetReachTarget({"Hand", target, turned, 1.0f});
  EXPECT_TRUE(rig.pose_dirty);
  rig.FinishPose(*person, nullptr, world);
  glm::mat4 hand = world * rig.node_transforms[kHand];
  EXPECT_NEAR(glm::distance(glm::vec3(hand[3]), target), 0.0f, 1e-3f);
  EXPECT_NEAR(Apart(NodeTransform::FromMatrix(hand).rotation, turned), 0.0f,
              0.1f);
  rig.ClearReachTarget("Hand");
  rig.FinishPose(*person, nullptr, world);
  EXPECT_NEAR(glm::distance(glm::vec3(rig.node_transforms[kHand][3]),
                            kPerson[kHand].at),
              0.0f, 1e-3f);
}

WIESEL_TEST(PoseBoundsHoldTheMeshInEveryPose) {
  auto person = MakePerson();
  for (size_t i = 0; i < kPerson.size(); i++) {
    person->skeleton.bones[i].inverse_bind_matrix =
        glm::translate(glm::mat4(1.0f), -kPerson[i].at);
  }
  auto mesh = std::make_shared<Mesh>();
  Vertex3D vertex{};
  vertex.ppos = kPerson[kHand].at + glm::vec3(0.1f, 0.02f, 0.0f);
  vertex.bone_indices[0] = kHand;
  vertex.bone_weights[0] = 1.0f;
  mesh->vertices.push_back(vertex);
  person->meshes.push_back(mesh);
  SkeletalAnimRuntime rig;
  rig.BuildRestPose(*person);
  for (int angle = 0; angle < 360; angle += 15) {
    rig.animated[kArm].rotation = Turn(static_cast<float>(angle), kZ);
    rig.animated[kHand].rotation = Turn(static_cast<float>(angle), kY);
    rig.FinishPose(*person, nullptr, glm::mat4(1.0f));
    glm::vec3 at(rig.bone_matrices[kHand] * glm::vec4(vertex.ppos, 1.0f));
    EXPECT_TRUE(glm::all(glm::greaterThanEqual(at, rig.pose_bounds.min)));
    EXPECT_TRUE(glm::all(glm::lessThanEqual(at, rig.pose_bounds.max)));
    EXPECT_LT(glm::distance(rig.pose_bounds.min, rig.pose_bounds.max), 0.4f);
  }
}

// --- Files ---

WIESEL_TEST(ControllerComesBackFromItsFileAsItWas) {
  AnimationController controller;
  controller.parameters = {{"speed", AnimParam::MakeFloat(1.5f)},
                           {"kind", AnimParam::MakeInt(3)},
                           {"armed", AnimParam::MakeBool(true)},
                           {"fire", AnimParam::MakeTrigger()}};
  controller.parameters["armed"].fade = 0.25f;
  AnimationLayer layer;
  layer.name = "Upper";
  layer.mode = LayerMode::Additive;
  layer.model_space = true;
  layer.weight = 0.75f;
  layer.weight_parameter = "armed";
  layer.mask = {{"Chest", 0.5f}, {"Arm", 1.0f}};
  layer.default_state = "Move";
  layer.any_state_pos = {-40.0f, 12.0f};
  AnimationState state;
  state.name = "Move";
  state.motion = PointsAt(MotionKind::Directions, {{0.0f, 0.0f}, {1.0f, 2.0f}});
  state.motion.parameter_x = "side";
  state.motion.parameter_y = "ahead";
  state.motion.points[1].clip = AssetHandle::Generate();
  state.motion.points[1].speed = 1.25f;
  state.motion.points[0].own_time = true;
  state.speed_parameter = "pace";
  layer.states = {state};
  AnimationTransition transition = Go("", "Move", 0.4f);
  transition.exit_time = 0.8f;
  transition.keep_time = true;
  transition.conditions = {TransitionCondition::Trigger("fire"),
                           TransitionCondition::FloatGreater("speed", 2.0f)};
  layer.transitions = {transition};
  controller.layers = {layer};
  RigConstraint hold;
  hold.name = "Hold";
  hold.weight_parameter = "armed";
  hold.settings = ReachConstraint{"Hand", "Weapon", {1, 2, 3}, {4, 5, 6},
                                  0.5f,   0.25f,    {7, 8, 9}};
  RigConstraint feet;
  feet.settings = FeetConstraint{{"Foot"}, false, "stride", "heading"};
  controller.constraints = {
      TurnBy({{"Hips", 1.0f}, {"Chest", -1.0f}}, kX, "lean"), hold, feet};
  ClothConstraint skirt;
  skirt.strands = {"Skirt0", "Skirt1"};
  skirt.closed = true;
  skirt.stiffness = 81.0f;
  skirt.damping = 3.0f;
  skirt.air = 2.0f;
  skirt.inertia = 0.5f;
  skirt.swing = 40.0f;
  skirt.bodies = {{"UpLeg", "Leg", 0.09f, 0.06f}};
  controller.constraints.emplace_back().settings = skirt;

  nlohmann::json saved = SaveAnimationController(controller);
  std::shared_ptr<AnimationController> loaded = LoadAnimationController(saved);
  EXPECT_TRUE(loaded != nullptr);
  // Whatever is saved came back, and what matters is saved.
  EXPECT_TRUE(SaveAnimationController(*loaded) == saved);
  const AnimationLayer& got = loaded->layers.at(0);
  EXPECT_TRUE(got.model_space && got.mode == LayerMode::Additive);
  EXPECT_TRUE(got.states.at(0).motion.points.at(1).clip ==
              state.motion.points[1].clip);
  EXPECT_NEAR(got.transitions.at(0).exit_time, 0.8f, 1e-6f);
  EXPECT_TRUE(got.transitions.at(0).keep_time);
  EXPECT_TRUE(got.transitions.at(0).conditions.size() == 2);
  const auto& reach =
      std::get<ReachConstraint>(loaded->constraints.at(1).settings);
  EXPECT_NEAR(reach.pole.z, 9.0f, 1e-6f);
  EXPECT_TRUE(std::get<ClothConstraint>(loaded->constraints.at(3).settings) ==
              skirt);
  EXPECT_TRUE(ClipsOf(*loaded).size() == 1);
  EXPECT_NEAR(loaded->parameters["armed"].fade, 0.25f, 1e-6f);

  saved["version"] = 1;
  EXPECT_TRUE(LoadAnimationController(saved) == nullptr);
}
