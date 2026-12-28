//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "animation/w_animation_controller_serializer.h"

#include <nlohmann/json.hpp>

#include "util/w_logger.h"

namespace wiesel {

namespace {

using nlohmann::json;

constexpr int kVersion = 2;

constexpr std::array<const char*, 4> kMotionKinds = {"Clip", "Line", "Plane",
                                                     "Directions"};
constexpr std::array<const char*, 2> kLayerModes = {"Override", "Additive"};
constexpr std::array<const char*, 4> kParamTypes = {"Bool", "Int", "Float",
                                                    "Trigger"};

// The place of a saved name in a list, the first one for a name nobody knows.
template <typename T, size_t N>
T Named(const std::array<const char*, N>& names, const std::string& name) {
  for (size_t i = 0; i < N; i++) {
    if (name == names[i]) {
      return static_cast<T>(i);
    }
  }
  return static_cast<T>(0);
}

void ParseTransitionConditions(const nlohmann::json& conds_json,
                               std::vector<TransitionCondition>& out) {
  for (const auto& condj : conds_json) {
    TransitionCondition cond;
    cond.param_name = condj.value("param", "");

    std::string type_str = condj.value("type", "Bool");
    if (type_str == "Bool") {
      cond.param_type = AnimParamType::Bool;
    } else if (type_str == "Int") {
      cond.param_type = AnimParamType::Int;
    } else if (type_str == "Float") {
      cond.param_type = AnimParamType::Float;
    } else if (type_str == "Trigger") {
      cond.param_type = AnimParamType::Trigger;
    }

    std::string op_str = condj.value("op", "Equals");
    if (op_str == "Equals") {
      cond.op = ConditionOp::Equals;
    } else if (op_str == "NotEquals") {
      cond.op = ConditionOp::NotEquals;
    } else if (op_str == "Greater") {
      cond.op = ConditionOp::Greater;
    } else if (op_str == "Less") {
      cond.op = ConditionOp::Less;
    }

    if (cond.param_type == AnimParamType::Bool ||
        cond.param_type == AnimParamType::Trigger) {
      cond.value.b = condj.value("value", true);
    } else if (cond.param_type == AnimParamType::Int) {
      cond.value.i = condj.value("value", 0);
    } else if (cond.param_type == AnimParamType::Float) {
      cond.value.f = condj.value("value", 0.0f);
    }

    if (!cond.param_name.empty()) {
      out.push_back(std::move(cond));
    }
  }
}

nlohmann::json SerializeTransitionConditions(
    const std::vector<TransitionCondition>& conditions) {
  nlohmann::json arr = nlohmann::json::array();
  for (const auto& cond : conditions) {
    nlohmann::json cj;
    cj["param"] = cond.param_name;

    switch (cond.param_type) {
      case AnimParamType::Bool:
        cj["type"] = "Bool";
        cj["value"] = cond.value.b;
        break;
      case AnimParamType::Int:
        cj["type"] = "Int";
        cj["value"] = cond.value.i;
        break;
      case AnimParamType::Float:
        cj["type"] = "Float";
        cj["value"] = cond.value.f;
        break;
      case AnimParamType::Trigger:
        cj["type"] = "Trigger";
        cj["value"] = cond.value.b;
        break;
    }

    switch (cond.op) {
      case ConditionOp::Equals:
        cj["op"] = "Equals";
        break;
      case ConditionOp::NotEquals:
        cj["op"] = "NotEquals";
        break;
      case ConditionOp::Greater:
        cj["op"] = "Greater";
        break;
      case ConditionOp::Less:
        cj["op"] = "Less";
        break;
    }
    arr.push_back(cj);
  }
  return arr;
}

json SaveVector(const glm::vec3& v) {
  return {v.x, v.y, v.z};
}

glm::vec3 LoadVector(const json& saved, const char* key,
                     const glm::vec3& fallback) {
  std::vector<float> v =
      saved.value(key, std::vector<float>{fallback.x, fallback.y, fallback.z});
  return v.size() == 3 ? glm::vec3(v[0], v[1], v[2]) : fallback;
}

glm::vec2 LoadPoint(const json& saved, const char* key) {
  std::vector<float> v = saved.value(key, std::vector<float>{0.0f, 0.0f});
  return v.size() == 2 ? glm::vec2(v[0], v[1]) : glm::vec2(0.0f);
}

// Settings that change nothing are not written.
void SaveName(json& out, const char* key, const std::string& name) {
  if (!name.empty()) {
    out[key] = name;
  }
}

json SaveBones(const std::vector<BoneWeight>& bones) {
  json out = json::array();
  for (const BoneWeight& bone : bones) {
    out.push_back({{"bone", bone.bone}, {"weight", bone.weight}});
  }
  return out;
}

std::vector<BoneWeight> LoadBones(const json& saved, const char* key) {
  std::vector<BoneWeight> out;
  for (const json& bone : saved.value(key, json::array())) {
    out.push_back({bone.value("bone", ""), bone.value("weight", 1.0f)});
  }
  return out;
}

json SaveMotion(const Motion& motion) {
  json points = json::array();
  for (const MotionPoint& point : motion.points) {
    json saved = {{"at", {point.at.x, point.at.y}},
                  {"speed", point.speed},
                  {"own_time", point.own_time}};
    if (point.clip.IsValid()) {
      saved["clip"] = point.clip.ToString();
    }
    points.push_back(saved);
  }
  json out = {{"kind", kMotionKinds[static_cast<size_t>(motion.kind)]},
              {"points", points}};
  SaveName(out, "x", motion.parameter_x);
  SaveName(out, "y", motion.parameter_y);
  return out;
}

Motion LoadMotion(const json& saved) {
  Motion motion;
  motion.kind = Named<MotionKind>(kMotionKinds, saved.value("kind", ""));
  motion.parameter_x = saved.value("x", "");
  motion.parameter_y = saved.value("y", "");
  for (const json& entry : saved.value("points", json::array())) {
    MotionPoint point;
    std::string clip = entry.value("clip", "");
    if (!clip.empty()) {
      point.clip = AssetHandle::FromString(clip);
    }
    point.at = LoadPoint(entry, "at");
    point.speed = entry.value("speed", 1.0f);
    point.own_time = entry.value("own_time", false);
    motion.points.push_back(point);
  }
  return motion;
}

json SaveLayer(const AnimationLayer& layer) {
  json states = json::array();
  for (const AnimationState& state : layer.states) {
    json saved = {{"name", state.name},
                  {"motion", SaveMotion(state.motion)},
                  {"speed", state.speed},
                  {"editor_pos", {state.editor_pos.x, state.editor_pos.y}},
                  {"editor_id", state.editor_id}};
    SaveName(saved, "speed_parameter", state.speed_parameter);
    states.push_back(saved);
  }
  json transitions = json::array();
  for (const AnimationTransition& transition : layer.transitions) {
    json saved = {{"from", transition.from_state},
                  {"to", transition.to_state},
                  {"blend", transition.blend_duration},
                  {"exit_time", transition.exit_time},
                  {"keep_time", transition.keep_time},
                  {"editor_id", transition.editor_id}};
    if (!transition.conditions.empty()) {
      saved["conditions"] =
          SerializeTransitionConditions(transition.conditions);
    }
    transitions.push_back(saved);
  }
  json out = {{"name", layer.name},
              {"mode", kLayerModes[static_cast<size_t>(layer.mode)]},
              {"model_space", layer.model_space},
              {"weight", layer.weight},
              {"mask", SaveBones(layer.mask)},
              {"default_state", layer.default_state},
              {"states", states},
              {"transitions", transitions}};
  SaveName(out, "weight_parameter", layer.weight_parameter);
  if (layer.any_state_pos) {
    out["any_state_pos"] = {layer.any_state_pos->x, layer.any_state_pos->y};
  }
  return out;
}

AnimationLayer LoadLayer(const json& saved) {
  AnimationLayer layer;
  layer.name = saved.value("name", "");
  layer.mode = Named<LayerMode>(kLayerModes, saved.value("mode", ""));
  layer.model_space = saved.value("model_space", false);
  layer.weight = saved.value("weight", 1.0f);
  layer.weight_parameter = saved.value("weight_parameter", "");
  layer.mask = LoadBones(saved, "mask");
  layer.default_state = saved.value("default_state", "");
  if (saved.contains("any_state_pos")) {
    layer.any_state_pos = LoadPoint(saved, "any_state_pos");
  }
  for (const json& entry : saved.value("states", json::array())) {
    AnimationState state;
    state.name = entry.value("name", "");
    state.motion = LoadMotion(entry.value("motion", json::object()));
    state.speed = entry.value("speed", 1.0f);
    state.speed_parameter = entry.value("speed_parameter", "");
    state.editor_pos = LoadPoint(entry, "editor_pos");
    state.editor_id = entry.value("editor_id", -1);
    if (!state.name.empty()) {
      layer.states.push_back(std::move(state));
    }
  }
  for (const json& entry : saved.value("transitions", json::array())) {
    AnimationTransition transition;
    transition.from_state = entry.value("from", "");
    transition.to_state = entry.value("to", "");
    transition.blend_duration = entry.value("blend", 0.0f);
    transition.exit_time = entry.value("exit_time", -1.0f);
    transition.keep_time = entry.value("keep_time", false);
    transition.editor_id = entry.value("editor_id", -1);
    ParseTransitionConditions(entry.value("conditions", json::array()),
                              transition.conditions);
    if (!transition.to_state.empty()) {
      layer.transitions.push_back(std::move(transition));
    }
  }
  return layer;
}

json SaveConstraint(const RigConstraint& constraint) {
  json out = {{"name", constraint.name}, {"weight", constraint.weight}};
  SaveName(out, "weight_parameter", constraint.weight_parameter);
  if (const auto* turn = std::get_if<TurnConstraint>(&constraint.settings)) {
    out["type"] = "Turn";
    out["bones"] = SaveBones(turn->bones);
    out["axis"] = SaveVector(turn->axis);
    out["parameter"] = turn->parameter;
    out["scale"] = turn->scale;
  } else if (const auto* reach =
                 std::get_if<ReachConstraint>(&constraint.settings)) {
    out["type"] = "Reach";
    out["bone"] = reach->bone;
    out["target"] = reach->target;
    out["position"] = SaveVector(reach->position);
    out["rotation"] = SaveVector(reach->rotation);
    out["rotation_weight"] = reach->rotation_weight;
    out["twist"] = reach->twist;
    out["pole"] = SaveVector(reach->pole);
  } else if (const auto* feet =
                 std::get_if<FeetConstraint>(&constraint.settings)) {
    out["type"] = "Feet";
    out["bones"] = feet->bones;
    out["stay_above_ground"] = feet->stay_above_ground;
    SaveName(out, "stride_parameter", feet->stride_parameter);
    SaveName(out, "heading_parameter", feet->heading_parameter);
  } else {
    const auto& cloth = std::get<ClothConstraint>(constraint.settings);
    out["type"] = "Cloth";
    out["strands"] = cloth.strands;
    out["closed"] = cloth.closed;
    out["stiffness"] = cloth.stiffness;
    out["damping"] = cloth.damping;
    out["air"] = cloth.air;
    out["inertia"] = cloth.inertia;
    out["swing"] = cloth.swing;
    json bodies = json::array();
    for (const ClothConstraint::Body& body : cloth.bodies) {
      bodies.push_back({{"from", body.from},
                        {"to", body.to},
                        {"radius", body.radius},
                        {"end_radius", body.end_radius}});
    }
    out["bodies"] = bodies;
  }
  return out;
}

RigConstraint LoadConstraint(const json& saved) {
  RigConstraint constraint;
  constraint.name = saved.value("name", "");
  constraint.weight = saved.value("weight", 1.0f);
  constraint.weight_parameter = saved.value("weight_parameter", "");
  std::string type = saved.value("type", "Turn");
  if (type == "Reach") {
    ReachConstraint reach;
    reach.bone = saved.value("bone", "");
    reach.target = saved.value("target", "");
    reach.position = LoadVector(saved, "position", reach.position);
    reach.rotation = LoadVector(saved, "rotation", reach.rotation);
    reach.rotation_weight =
        saved.value("rotation_weight", reach.rotation_weight);
    reach.twist = saved.value("twist", reach.twist);
    reach.pole = LoadVector(saved, "pole", reach.pole);
    constraint.settings = reach;
  } else if (type == "Feet") {
    FeetConstraint feet;
    feet.bones = saved.value("bones", std::vector<std::string>());
    feet.stay_above_ground = saved.value("stay_above_ground", true);
    feet.stride_parameter = saved.value("stride_parameter", "");
    feet.heading_parameter = saved.value("heading_parameter", "");
    constraint.settings = feet;
  } else if (type == "Cloth") {
    ClothConstraint cloth;
    cloth.strands = saved.value("strands", std::vector<std::string>());
    cloth.closed = saved.value("closed", cloth.closed);
    cloth.stiffness = saved.value("stiffness", cloth.stiffness);
    cloth.damping = saved.value("damping", cloth.damping);
    cloth.air = saved.value("air", cloth.air);
    cloth.inertia = saved.value("inertia", cloth.inertia);
    cloth.swing = saved.value("swing", cloth.swing);
    for (const json& entry : saved.value("bodies", json::array())) {
      ClothConstraint::Body body;
      body.from = entry.value("from", "");
      body.to = entry.value("to", "");
      body.radius = entry.value("radius", body.radius);
      body.end_radius = entry.value("end_radius", body.radius);
      cloth.bodies.push_back(std::move(body));
    }
    constraint.settings = cloth;
  } else {
    TurnConstraint turn;
    turn.bones = LoadBones(saved, "bones");
    turn.axis = LoadVector(saved, "axis", turn.axis);
    turn.parameter = saved.value("parameter", "");
    turn.scale = saved.value("scale", turn.scale);
    constraint.settings = turn;
  }
  return constraint;
}

json SaveParameter(const AnimParam& parameter) {
  json out = {{"type", kParamTypes[static_cast<size_t>(parameter.type)]}};
  switch (parameter.type) {
    case AnimParamType::Bool:
      out["value"] = parameter.b;
      break;
    case AnimParamType::Int:
      out["value"] = parameter.i;
      break;
    case AnimParamType::Float:
      out["value"] = parameter.f;
      break;
    case AnimParamType::Trigger:
      break;
  }
  if (parameter.fade > 0.0f) {
    out["fade"] = parameter.fade;
  }
  return out;
}

AnimParam LoadValue(const json& saved) {
  switch (Named<AnimParamType>(kParamTypes, saved.value("type", ""))) {
    case AnimParamType::Int:
      return AnimParam::MakeInt(saved.value("value", 0));
    case AnimParamType::Float:
      return AnimParam::MakeFloat(saved.value("value", 0.0f));
    case AnimParamType::Trigger:
      return AnimParam::MakeTrigger();
    default:
      return AnimParam::MakeBool(saved.value("value", false));
  }
}

AnimParam LoadParameter(const json& saved) {
  AnimParam parameter = LoadValue(saved);
  parameter.fade = saved.value("fade", 0.0f);
  return parameter;
}

}  // namespace

json SaveAnimationController(const AnimationController& controller) {
  json parameters = json::object();
  for (const auto& [name, parameter] : controller.parameters) {
    parameters[name] = SaveParameter(parameter);
  }
  json layers = json::array();
  for (const AnimationLayer& layer : controller.layers) {
    layers.push_back(SaveLayer(layer));
  }
  json constraints = json::array();
  for (const RigConstraint& constraint : controller.constraints) {
    constraints.push_back(SaveConstraint(constraint));
  }
  return {{"version", kVersion},
          {"parameters", parameters},
          {"layers", layers},
          {"constraints", constraints}};
}

std::shared_ptr<AnimationController> LoadAnimationController(
    const json& saved) {
  if (saved.value("version", 0) != kVersion) {
    LOG_ERROR("An animation controller is of version {} and not {}",
              saved.value("version", 0), kVersion);
    return nullptr;
  }
  auto controller = std::make_shared<AnimationController>();
  for (const auto& [name, parameter] :
       saved.value("parameters", json::object()).items()) {
    controller->parameters[name] = LoadParameter(parameter);
  }
  for (const json& layer : saved.value("layers", json::array())) {
    controller->layers.push_back(LoadLayer(layer));
  }
  for (const json& constraint : saved.value("constraints", json::array())) {
    controller->constraints.push_back(LoadConstraint(constraint));
  }
  return controller;
}

std::vector<AssetHandle> ClipsOf(const AnimationController& controller) {
  std::vector<AssetHandle> clips;
  for (const AnimationLayer& layer : controller.layers) {
    for (const AnimationState& state : layer.states) {
      for (const MotionPoint& point : state.motion.points) {
        if (point.clip.IsValid()) {
          clips.push_back(point.clip);
        }
      }
    }
  }
  return clips;
}

}  // namespace wiesel
