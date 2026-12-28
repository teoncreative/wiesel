//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#pragma once

#include <variant>

#include "asset/w_asset_handle.h"
#include "w_pch.h"

namespace wiesel {

enum class AnimParamType { Bool, Int, Float, Trigger };

struct AnimParam {
  AnimParamType type = AnimParamType::Bool;

  union {
    bool b;
    int i;
    float f;
  };

  // Seconds in which weights and blends follow a new value, so that a switch
  // does not make the rig jump. Conditions see the value itself.
  float fade = 0.0f;

  AnimParam() : type(AnimParamType::Bool), b(false) {}

  AnimParam(AnimParamType t, bool val) : type(t), b(val) {}

  AnimParam(AnimParamType t, int val) : type(t), i(val) {}

  AnimParam(AnimParamType t, float val) : type(t), f(val) {}

  static AnimParam MakeBool(bool val) { return {AnimParamType::Bool, val}; }

  static AnimParam MakeInt(int val) { return {AnimParamType::Int, val}; }

  static AnimParam MakeFloat(float val) { return {AnimParamType::Float, val}; }

  static AnimParam MakeTrigger() {
    AnimParam p;
    p.type = AnimParamType::Trigger;
    p.b = false;
    return p;
  }
};

enum class ConditionOp { Equals, NotEquals, Greater, Less };

struct TransitionCondition {
  std::string param_name;
  ConditionOp op = ConditionOp::Equals;
  AnimParamType param_type = AnimParamType::Bool;

  union {
    bool b;
    int i;
    float f;
  } value = {.b = true};

  static TransitionCondition BoolEquals(const std::string& name, bool val) {
    TransitionCondition c;
    c.param_name = name;
    c.op = ConditionOp::Equals;
    c.param_type = AnimParamType::Bool;
    c.value.b = val;
    return c;
  }

  static TransitionCondition Trigger(const std::string& name) {
    TransitionCondition c;
    c.param_name = name;
    c.op = ConditionOp::Equals;
    c.param_type = AnimParamType::Trigger;
    c.value.b = true;
    return c;
  }

  static TransitionCondition FloatGreater(const std::string& name, float val) {
    TransitionCondition c;
    c.param_name = name;
    c.op = ConditionOp::Greater;
    c.param_type = AnimParamType::Float;
    c.value.f = val;
    return c;
  }

  static TransitionCondition FloatLess(const std::string& name, float val) {
    TransitionCondition c;
    c.param_name = name;
    c.op = ConditionOp::Less;
    c.param_type = AnimParamType::Float;
    c.value.f = val;
    return c;
  }

  static TransitionCondition IntEquals(const std::string& name, int val) {
    TransitionCondition c;
    c.param_name = name;
    c.op = ConditionOp::Equals;
    c.param_type = AnimParamType::Int;
    c.value.i = val;
    return c;
  }
};

// --- What a state plays ---

enum class MotionKind {
  Clip,        // one clip
  Line,        // blended by one parameter
  Plane,       // blended by two parameters
  Directions,  // the same, but the points are velocities around a center
};

struct MotionPoint {
  AssetHandle clip;  // -> .wanimclip
  // Where the parameters have to be for this clip alone to play.
  glm::vec2 at = {0.0f, 0.0f};
  float speed = 1.0f;
  // Clips that are blended run through their loops together, so that steps
  // of different length keep the same foot in front. A clip without steps,
  // such as standing around, runs on its own, and the speed parameter of the
  // state does not change it.
  bool own_time = false;
};

struct Motion {
  MotionKind kind = MotionKind::Clip;
  std::string parameter_x;
  std::string parameter_y;
  std::vector<MotionPoint> points;
};

// How much of each point plays with the parameters at `at`. Adds up to 1.
std::vector<float> BlendWeights(const Motion& motion, glm::vec2 at);

struct AnimationState {
  std::string name;
  Motion motion;
  float speed = 1.0f;
  std::string speed_parameter;  // multiplies the speed, empty = none
  // Editor layout (persisted in asset, not used at runtime)
  glm::vec2 editor_pos = {0.0f, 0.0f};
  int32_t editor_id = -1;
};

struct AnimationTransition {
  std::string from_state;  // empty = "any state"
  std::string to_state;
  float blend_duration = 0.25f;  // seconds
  // How many times the motion has to have played, 1 for once to its end.
  // Negative = does not matter.
  float exit_time = -1.0f;
  // Goes on at the same place of the loop, as between two kinds of walking.
  bool keep_time = false;
  // All have to hold. A transition to the state it is already in starts it
  // over, and needs a trigger.
  std::vector<TransitionCondition> conditions;
  // Editor metadata
  int32_t editor_id = -1;
};

// --- Layers ---

struct BoneWeight {
  std::string bone;
  float weight = 1.0f;
};

enum class LayerMode {
  Override,  // replaces what the layers below made
  Additive,  // adds how far its motion goes from its first frame
};

// A state machine for the whole body or a part of it.
struct AnimationLayer {
  std::string name;
  LayerMode mode = LayerMode::Override;
  // Bones turn as in the motion no matter how the layers below turn the
  // bones above them. Keeps aiming arms steady over a running body.
  bool model_space = false;
  float weight = 1.0f;
  std::string weight_parameter;  // multiplies the weight, empty = none
  // The bones it moves, each with everything below it. An entry further down
  // the body counts instead of the ones above. Empty = the whole body.
  std::vector<BoneWeight> mask;

  std::string default_state;
  std::vector<AnimationState> states;
  std::vector<AnimationTransition> transitions;
  // Where the editor shows "any state", if it was moved there.
  std::optional<glm::vec2> any_state_pos;

  int32_t FindState(const std::string& state_name) const;
};

// --- Constraints, applied to the finished pose in order ---

// Turns bones by a parameter in degrees, around an axis of the model. With
// the hips at 1 and three bones of the spine at -1/3 the legs walk one way
// while the chest keeps facing another.
struct TurnConstraint {
  std::vector<BoneWeight> bones;
  glm::vec3 axis = {0.0f, 1.0f, 0.0f};
  std::string parameter;
  float scale = 1.0f;
};

// Bends an arm or a leg so that its last bone reaches a target: a node of
// the model with an offset in its space, or what a script sets.
struct ReachConstraint {
  std::string bone;  // hand or foot, the two bones above it bend
  std::string target;
  glm::vec3 position = {0.0f, 0.0f, 0.0f};
  glm::vec3 rotation = {0.0f, 0.0f, 0.0f};  // Euler angles in degrees
  // How far the bone turns like the target, and how much of that turn the
  // forearm takes over so that the wrist does not twist.
  float rotation_weight = 1.0f;
  float twist = 0.5f;
  // Where in the space of the model the elbow or knee points. Zero keeps
  // the side the animation bends it to.
  glm::vec3 pole = {0.0f, 0.0f, 0.0f};
};

// Keeps feet above the ground and makes steps longer or shorter.
struct FeetConstraint {
  std::vector<std::string> bones;
  bool stay_above_ground = true;
  // Length of a step next to the one in the motion, and the way the steps
  // go in degrees around the up axis. Empty = as in the motion, forward.
  std::string stride_parameter;
  std::string heading_parameter;
};

// Strands of bones that hang from the body and swing by themselves, as in a
// skirt, a cape or hair. They come to rest the way they were made.
struct ClothConstraint {
  // A round part of the body from one bone to another that pushes the cloth
  // away. Where the cloth lies closer than that at rest, it may stay so.
  struct Body {
    std::string from;
    std::string to;
    float radius = 0.1f;
    float end_radius = 0.1f;

    bool operator==(const Body&) const = default;
  };

  // The first bone of every strand. The last bone of a strand is only its
  // end. Neighbors in the list hold together.
  std::vector<std::string> strands;
  bool closed = false;  // the last strand is a neighbor of the first
  // How strongly it goes back to its shape, in 1/s^2: it swings
  // sqrt(stiffness) / 6.28 times a second.
  float stiffness = 60.0f;
  float damping = 4.0f;  // how fast swinging calms down, in 1/s
  float air = 1.0f;      // how much it stays behind a body that moves, in 1/s
  // How much it feels of the way the whole rig goes and turns, from 0 to 1.
  // Characters of a game start, stop and turn faster than cloth could follow.
  float inertia = 0.25f;
  // How far a piece of a strand may turn away from where the animation has it,
  // in degrees. Only the body pushes it further. 180 = as far as it likes.
  float swing = 180.0f;
  std::vector<Body> bodies;

  bool operator==(const ClothConstraint&) const = default;
};

struct RigConstraint {
  std::string name;
  float weight = 1.0f;
  std::string weight_parameter;  // multiplies the weight, empty = none
  std::variant<TurnConstraint, ReachConstraint, FeetConstraint, ClothConstraint>
      settings;
};

// A .wanimcontroller asset. Knows nothing about the model that plays it or
// what kind of clips it uses.
struct AnimationController {
  std::map<std::string, AnimParam> parameters;  // with their defaults
  std::vector<AnimationLayer> layers;           // from the bottom up
  std::vector<RigConstraint> constraints;

  int32_t FindLayer(const std::string& name) const;
};

}  // namespace wiesel
