//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "w_anim_controller_edit.h"

#include <nlohmann/json.hpp>

#include "animation/w_animation_controller_serializer.h"

namespace wiesel::editor {

namespace {

template <typename T>
T* FindById(std::vector<T>& list, int32_t id) {
  auto it = std::find_if(list.begin(), list.end(), [id](const T& entry) {
    return entry.editor_id == id;
  });
  return it == list.end() ? nullptr : &*it;
}

int32_t NextId(const AnimationLayer& layer) {
  int32_t last = 0;
  for (const AnimationState& state : layer.states) {
    last = std::max(last, state.editor_id);
  }
  for (const AnimationTransition& transition : layer.transitions) {
    last = std::max(last, transition.editor_id);
  }
  return last + 1;
}

// Calls `visit` with every name of a parameter the controller holds.
template <typename Fn>
void VisitParameterNames(AnimationController& controller, Fn&& visit) {
  for (AnimationLayer& layer : controller.layers) {
    visit(layer.weight_parameter);
    for (AnimationState& state : layer.states) {
      visit(state.speed_parameter);
      visit(state.motion.parameter_x);
      visit(state.motion.parameter_y);
    }
    for (AnimationTransition& transition : layer.transitions) {
      for (TransitionCondition& condition : transition.conditions) {
        visit(condition.param_name);
      }
    }
  }
  for (RigConstraint& constraint : controller.constraints) {
    visit(constraint.weight_parameter);
    if (auto* turn = std::get_if<TurnConstraint>(&constraint.settings)) {
      visit(turn->parameter);
    } else if (auto* feet = std::get_if<FeetConstraint>(&constraint.settings)) {
      visit(feet->stride_parameter);
      visit(feet->heading_parameter);
    }
  }
}

}  // namespace

AnimationController MakeAnimationController() {
  AnimationController controller;
  controller.layers.emplace_back().name = "Base";
  return controller;
}

void AssignEditorIds(AnimationLayer& layer) {
  std::set<int32_t> used;
  int32_t next = NextId(layer);
  // 0 stands for any state in the graph.
  auto assign = [&used, &next](int32_t& id) {
    if (id <= 0 || !used.insert(id).second) {
      id = next++;
    }
  };
  for (AnimationState& state : layer.states) {
    assign(state.editor_id);
  }
  for (AnimationTransition& transition : layer.transitions) {
    assign(transition.editor_id);
  }
}

std::string FreeName(const std::string& wanted,
                     const std::function<bool(const std::string&)>& taken) {
  std::string name = wanted;
  for (int i = 2; taken(name); i++) {
    name = wanted + " " + std::to_string(i);
  }
  return name;
}

int32_t AddLayer(AnimationController& controller) {
  AnimationLayer layer;
  layer.name = FreeName(
      controller.layers.empty() ? "Base" : "Layer",
      [&](const std::string& name) { return controller.FindLayer(name) >= 0; });
  controller.layers.push_back(std::move(layer));
  return static_cast<int32_t>(controller.layers.size()) - 1;
}

bool RenameLayer(AnimationController& controller, size_t layer,
                 const std::string& name) {
  if (layer >= controller.layers.size() || name.empty() ||
      controller.FindLayer(name) >= 0) {
    return false;
  }
  controller.layers[layer].name = name;
  return true;
}

AnimationState* FindState(AnimationLayer& layer, int32_t id) {
  return FindById(layer.states, id);
}

AnimationTransition* FindTransition(AnimationLayer& layer, int32_t id) {
  return FindById(layer.transitions, id);
}

int32_t AddState(AnimationLayer& layer, glm::vec2 position) {
  AnimationState state;
  state.name = FreeName("State", [&layer](const std::string& name) {
    return layer.FindState(name) >= 0;
  });
  state.motion.points.emplace_back();
  state.editor_pos = position;
  state.editor_id = NextId(layer);
  if (layer.states.empty()) {
    layer.default_state = state.name;
  }
  layer.states.push_back(std::move(state));
  return layer.states.back().editor_id;
}

bool RenameState(AnimationLayer& layer, int32_t id, const std::string& name) {
  AnimationState* state = FindState(layer, id);
  if (!state || name.empty() || layer.FindState(name) >= 0) {
    return false;
  }
  std::string old = std::exchange(state->name, name);
  if (layer.default_state == old) {
    layer.default_state = name;
  }
  for (AnimationTransition& transition : layer.transitions) {
    if (transition.from_state == old) {
      transition.from_state = name;
    }
    if (transition.to_state == old) {
      transition.to_state = name;
    }
  }
  return true;
}

void RemoveState(AnimationLayer& layer, int32_t id) {
  const AnimationState* state = FindState(layer, id);
  if (!state) {
    return;
  }
  std::string name = state->name;
  std::erase_if(layer.transitions, [&name](const AnimationTransition& t) {
    return t.from_state == name || t.to_state == name;
  });
  std::erase_if(layer.states,
                [id](const AnimationState& s) { return s.editor_id == id; });
  if (layer.default_state == name) {
    layer.default_state = layer.states.empty() ? "" : layer.states[0].name;
  }
}

int32_t AddTransition(AnimationLayer& layer, const std::string& from,
                      const std::string& to) {
  AnimationTransition transition;
  transition.from_state = from;
  transition.to_state = to;
  transition.editor_id = NextId(layer);
  layer.transitions.push_back(std::move(transition));
  return layer.transitions.back().editor_id;
}

void RemoveTransition(AnimationLayer& layer, int32_t id) {
  std::erase_if(layer.transitions, [id](const AnimationTransition& t) {
    return t.editor_id == id;
  });
}

std::vector<int32_t> TransitionsOutOf(const AnimationLayer& layer,
                                      const std::string& state) {
  std::vector<int32_t> ids;
  for (const AnimationTransition& transition : layer.transitions) {
    if (transition.from_state.empty() || transition.from_state == state) {
      ids.push_back(transition.editor_id);
    }
  }
  return ids;
}

void MoveTransition(AnimationLayer& layer, const std::string& state, int32_t id,
                    bool earlier) {
  std::vector<int32_t> ids = TransitionsOutOf(layer, state);
  auto it = std::find(ids.begin(), ids.end(), id);
  if (it == ids.end() || (earlier ? it == ids.begin() : it + 1 == ids.end())) {
    return;
  }
  int32_t neighbor = earlier ? *(it - 1) : *(it + 1);
  auto index = [&layer](int32_t wanted) {
    return static_cast<size_t>(FindTransition(layer, wanted) -
                               layer.transitions.data());
  };
  // Moved and not swapped: the neighbor keeps its place among the
  // transitions of other states.
  MoveEntry(layer.transitions, index(id), index(neighbor));
}

std::string AddParameter(AnimationController& controller, AnimParamType type) {
  std::string name =
      FreeName("Parameter", [&controller](const std::string& taken) {
        return controller.parameters.contains(taken);
      });
  AnimParam& parameter = controller.parameters[name];
  switch (type) {
    case AnimParamType::Bool:
      parameter = AnimParam::MakeBool(false);
      break;
    case AnimParamType::Int:
      parameter = AnimParam::MakeInt(0);
      break;
    case AnimParamType::Float:
      parameter = AnimParam::MakeFloat(0.0f);
      break;
    case AnimParamType::Trigger:
      parameter = AnimParam::MakeTrigger();
      break;
  }
  return name;
}

bool RenameParameter(AnimationController& controller, std::string from,
                     const std::string& to) {
  auto it = controller.parameters.find(from);
  if (it == controller.parameters.end() || to.empty() ||
      controller.parameters.contains(to)) {
    return false;
  }
  controller.parameters[to] = it->second;
  controller.parameters.erase(from);
  VisitParameterNames(controller, [&from, &to](std::string& name) {
    if (name == from) {
      name = to;
    }
  });
  return true;
}

void SetConditionParameter(TransitionCondition& condition,
                           const std::string& name, AnimParamType type) {
  condition.param_name = name;
  if (condition.param_type == type) {
    return;
  }
  condition.param_type = type;
  switch (type) {
    case AnimParamType::Bool:
    case AnimParamType::Trigger:
      condition.op = ConditionOp::Equals;
      condition.value.b = true;
      break;
    case AnimParamType::Int:
      condition.op = ConditionOp::Equals;
      condition.value.i = 0;
      break;
    case AnimParamType::Float:
      condition.op = ConditionOp::Greater;
      condition.value.f = 0.0f;
      break;
  }
}

RigConstraint& AddConstraint(AnimationController& controller,
                             decltype(RigConstraint::settings) settings) {
  RigConstraint constraint;
  constraint.settings = std::move(settings);
  constraint.name = FreeName(
      ConstraintTypeName(constraint), [&controller](const std::string& name) {
        return std::ranges::contains(controller.constraints, name,
                                     &RigConstraint::name);
      });
  return controller.constraints.emplace_back(std::move(constraint));
}

const char* ConstraintTypeName(const RigConstraint& constraint) {
  constexpr const char* kNames[] = {"Turn", "Reach", "Feet", "Cloth"};
  return kNames[constraint.settings.index()];
}

// --- ControllerDraft ---

void ControllerDraft::Open(const AnimationController& saved) {
  data_ = saved;
  for (AnimationLayer& layer : data_.layers) {
    AssignEditorIds(layer);
  }
  history_.Reset(Snapshot());
  unpublished_ = false;
}

void ControllerDraft::Touch() {
  history_.Touch();
  unpublished_ = true;
}

std::shared_ptr<AnimationController> ControllerDraft::Publish() {
  if (!unpublished_) {
    return nullptr;
  }
  unpublished_ = false;
  return std::make_shared<AnimationController>(data_);
}

void ControllerDraft::Commit() {
  if (history_.IsPending()) {
    history_.Commit(Snapshot());
  }
}

bool ControllerDraft::Undo() {
  Commit();
  return Restore(history_.Undo());
}

bool ControllerDraft::Redo() {
  Commit();
  return Restore(history_.Redo());
}

void ControllerDraft::Revert() {
  Commit();
  std::string saved = history_.saved();
  Restore(&saved);
  history_.Commit(std::move(saved));
}

void ControllerDraft::MarkSaved() {
  Commit();
  history_.MarkSaved();
}

std::string ControllerDraft::Snapshot() const {
  return SaveAnimationController(data_).dump();
}

bool ControllerDraft::Restore(const std::string* snapshot) {
  if (!snapshot) {
    return false;
  }
  data_ = *LoadAnimationController(nlohmann::json::parse(*snapshot));
  unpublished_ = true;
  return true;
}

}  // namespace wiesel::editor
