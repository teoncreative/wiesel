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
// What the animation controller window does to a controller besides setting a
// field: names that are referred to elsewhere, lists whose order matters, and
// the copies that running animators get.
//

#include <nlohmann/json.hpp>

#include "animation/w_animation_controller_serializer.h"
#include "animation/w_animation_player.h"
#include "w_anim_controller_edit.h"
#include "w_test.h"

using namespace wiesel;
using namespace wiesel::editor;

namespace {

std::string StateName(AnimationLayer& layer, int32_t id) {
  const AnimationState* state = FindState(layer, id);
  return state ? state->name : "";
}

// Idle, Walk and Run, starting in Idle.
AnimationLayer MakeLayer() {
  AnimationLayer layer;
  for (const char* name : {"Idle", "Walk", "Run"}) {
    RenameState(layer, AddState(layer, {0.0f, 0.0f}), name);
  }
  return layer;
}

std::vector<std::string> LayerNames(const AnimationController& controller) {
  std::vector<std::string> names;
  for (const AnimationLayer& layer : controller.layers) {
    names.push_back(layer.name);
  }
  return names;
}

}  // namespace

WIESEL_TEST(ControllerEditNewAssetHasABaseLayer) {
  AnimationController controller = MakeAnimationController();
  EXPECT_TRUE(controller.layers.size() == 1);
  EXPECT_TRUE(controller.layers[0].name == "Base");
  EXPECT_TRUE(controller.layers[0].states.empty());
}

WIESEL_TEST(ControllerEditFirstStateIsTheDefault) {
  AnimationLayer layer = MakeLayer();
  EXPECT_TRUE(layer.default_state == "Idle");
  int32_t id = AddState(layer, {5.0f, 6.0f});
  EXPECT_TRUE(StateName(layer, id) == "State");
  EXPECT_TRUE(StateName(layer, AddState(layer, {})) == "State 2");
  EXPECT_TRUE(FindState(layer, id)->editor_pos == glm::vec2(5.0f, 6.0f));
}

WIESEL_TEST(ControllerEditRenameStateFollowsReferences) {
  AnimationLayer layer = MakeLayer();
  int32_t idle = layer.states[0].editor_id;
  AddTransition(layer, "Idle", "Walk");
  AddTransition(layer, "Walk", "Idle");
  AddTransition(layer, "", "Idle");
  AddTransition(layer, "Walk", "Run");

  EXPECT_TRUE(RenameState(layer, idle, "Stand"));
  EXPECT_TRUE(layer.default_state == "Stand");
  EXPECT_TRUE(layer.transitions[0].from_state == "Stand");
  EXPECT_TRUE(layer.transitions[1].to_state == "Stand");
  // Any state stays any state.
  EXPECT_TRUE(layer.transitions[2].from_state.empty());
  EXPECT_TRUE(layer.transitions[2].to_state == "Stand");
  EXPECT_TRUE(layer.transitions[3].from_state == "Walk");
  EXPECT_TRUE(layer.transitions[3].to_state == "Run");

  EXPECT_TRUE(!RenameState(layer, idle, "Walk"));
  EXPECT_TRUE(!RenameState(layer, idle, ""));
  EXPECT_TRUE(StateName(layer, idle) == "Stand");
}

WIESEL_TEST(ControllerEditRemoveStateTakesItsTransitions) {
  AnimationLayer layer = MakeLayer();
  AddTransition(layer, "Idle", "Walk");
  AddTransition(layer, "", "Idle");
  int32_t kept = AddTransition(layer, "Walk", "Run");
  RemoveState(layer, layer.states[0].editor_id);
  EXPECT_TRUE(layer.states.size() == 2);
  EXPECT_TRUE(layer.transitions.size() == 1);
  EXPECT_TRUE(layer.transitions[0].editor_id == kept);
  EXPECT_TRUE(layer.default_state == "Walk");
}

WIESEL_TEST(ControllerEditIdsAreUniqueInALayer) {
  AnimationLayer layer = MakeLayer();
  AddTransition(layer, "Idle", "Walk");
  layer.states[0].editor_id = -1;
  layer.states[1].editor_id = 7;
  layer.states[2].editor_id = 7;
  layer.transitions[0].editor_id = 0;
  AssignEditorIds(layer);
  std::set<int32_t> ids = {layer.transitions[0].editor_id};
  for (const AnimationState& state : layer.states) {
    ids.insert(state.editor_id);
  }
  EXPECT_TRUE(ids.size() == 4);
  EXPECT_TRUE(*ids.begin() > 0);
  EXPECT_TRUE(layer.states[1].editor_id == 7);
}

WIESEL_TEST(ControllerEditAnyStateTransitionPlays) {
  AnimationController controller = MakeAnimationController();
  controller.layers[0] = MakeLayer();
  controller.parameters["hit"] = AnimParam::MakeTrigger();
  AnimationLayer& layer = controller.layers[0];
  int32_t id = AddTransition(layer, "", "Run");
  SetConditionParameter(FindTransition(layer, id)->conditions.emplace_back(),
                        "hit", AnimParamType::Trigger);

  // It has to survive the file, where an empty name could get lost.
  auto loaded = LoadAnimationController(SaveAnimationController(controller));
  AnimationPlayer player;
  player.SetController(loaded);
  auto no_clips = [](AssetHandle) {
    return AnimationPlayer::ClipPtr();
  };
  player.Advance(0.1f, no_clips);
  EXPECT_TRUE(player.CurrentState() == "Idle");
  player.SetTrigger("hit");
  player.Advance(0.1f, no_clips);
  EXPECT_TRUE(player.CurrentState() == "Run");
}

WIESEL_TEST(ControllerEditTransitionOrder) {
  AnimationLayer layer = MakeLayer();
  int32_t to_walk = AddTransition(layer, "Idle", "Walk");
  int32_t unrelated = AddTransition(layer, "Walk", "Run");
  int32_t any = AddTransition(layer, "", "Run");
  int32_t to_run = AddTransition(layer, "Idle", "Run");
  using Ids = std::vector<int32_t>;
  EXPECT_TRUE(TransitionsOutOf(layer, "Idle") == Ids({to_walk, any, to_run}));
  EXPECT_TRUE(TransitionsOutOf(layer, "Walk") == Ids({unrelated, any}));

  MoveTransition(layer, "Idle", to_run, true);
  EXPECT_TRUE(TransitionsOutOf(layer, "Idle") == Ids({to_walk, to_run, any}));
  MoveTransition(layer, "Idle", to_run, true);
  EXPECT_TRUE(TransitionsOutOf(layer, "Idle") == Ids({to_run, to_walk, any}));
  // Already first.
  MoveTransition(layer, "Idle", to_run, true);
  EXPECT_TRUE(TransitionsOutOf(layer, "Idle") == Ids({to_run, to_walk, any}));
  MoveTransition(layer, "Idle", to_run, false);
  EXPECT_TRUE(TransitionsOutOf(layer, "Idle") == Ids({to_walk, to_run, any}));
  EXPECT_TRUE(TransitionsOutOf(layer, "Walk") == Ids({unrelated, any}));
}

WIESEL_TEST(ControllerEditLayers) {
  AnimationController controller = MakeAnimationController();
  AddLayer(controller);
  EXPECT_TRUE(AddLayer(controller) == 2);
  using Names = std::vector<std::string>;
  EXPECT_TRUE(LayerNames(controller) == Names({"Base", "Layer", "Layer 2"}));
  MoveEntry(controller.layers, 0, 2);
  EXPECT_TRUE(LayerNames(controller) == Names({"Layer", "Layer 2", "Base"}));
  MoveEntry(controller.layers, 2, 1);
  EXPECT_TRUE(LayerNames(controller) == Names({"Layer", "Base", "Layer 2"}));
  MoveEntry(controller.layers, 0, 3);
  EXPECT_TRUE(LayerNames(controller) == Names({"Layer", "Base", "Layer 2"}));
  EXPECT_TRUE(RenameLayer(controller, 0, "Arms"));
  EXPECT_TRUE(!RenameLayer(controller, 0, "Base"));
  EXPECT_TRUE(!RenameLayer(controller, 0, ""));
}

WIESEL_TEST(ControllerEditRenameParameterFollowsReferences) {
  AnimationController controller = MakeAnimationController();
  EXPECT_TRUE(AddParameter(controller, AnimParamType::Float) == "Parameter");
  EXPECT_TRUE(AddParameter(controller, AnimParamType::Bool) == "Parameter 2");
  controller.parameters["Parameter"].f = 3.0f;
  controller.parameters["Parameter"].fade = 0.5f;
  AnimationLayer& layer = controller.layers[0];
  layer.weight_parameter = "Parameter";
  AddState(layer, {});
  layer.states[0].speed_parameter = "Parameter";
  layer.states[0].motion.parameter_x = "Parameter";
  layer.states[0].motion.parameter_y = "Parameter 2";
  AddTransition(layer, "", "State");
  SetConditionParameter(layer.transitions[0].conditions.emplace_back(),
                        "Parameter", AnimParamType::Float);
  auto& turn = std::get<TurnConstraint>(
      AddConstraint(controller, TurnConstraint()).settings);
  turn.parameter = "Parameter";
  auto& feet_constraint = AddConstraint(controller, FeetConstraint());
  feet_constraint.weight_parameter = "Parameter";
  auto& feet = std::get<FeetConstraint>(feet_constraint.settings);
  feet.stride_parameter = "Parameter";
  feet.heading_parameter = "Parameter";

  EXPECT_TRUE(!RenameParameter(controller, "Parameter", "Parameter 2"));
  EXPECT_TRUE(!RenameParameter(controller, "nothing", "speed"));
  // The name in the map itself, which goes away on the way.
  EXPECT_TRUE(RenameParameter(controller, controller.parameters.begin()->first,
                              "speed"));
  EXPECT_NEAR(controller.parameters.at("speed").f, 3.0f, 0.0f);
  EXPECT_NEAR(controller.parameters.at("speed").fade, 0.5f, 0.0f);
  EXPECT_TRUE(!controller.parameters.contains("Parameter"));
  std::string saved = SaveAnimationController(controller).dump();
  EXPECT_TRUE(saved.find("\"Parameter\"") == std::string::npos);
  EXPECT_TRUE(layer.states[0].motion.parameter_y == "Parameter 2");
  EXPECT_TRUE(std::get<FeetConstraint>(controller.constraints[1].settings)
                  .heading_parameter == "speed");
}

WIESEL_TEST(ControllerEditConditionFitsItsParameter) {
  TransitionCondition condition;
  SetConditionParameter(condition, "speed", AnimParamType::Float);
  EXPECT_TRUE(condition.op == ConditionOp::Greater);
  // Not what the bool before it left in the same place.
  EXPECT_NEAR(condition.value.f, 0.0f, 0.0f);
  condition.op = ConditionOp::Less;
  condition.value.f = 2.5f;
  SetConditionParameter(condition, "height", AnimParamType::Float);
  EXPECT_TRUE(condition.param_name == "height");
  EXPECT_TRUE(condition.op == ConditionOp::Less);
  EXPECT_NEAR(condition.value.f, 2.5f, 0.0f);
  SetConditionParameter(condition, "jump", AnimParamType::Trigger);
  EXPECT_TRUE(condition.op == ConditionOp::Equals);
  EXPECT_TRUE(condition.value.b);
}

WIESEL_TEST(ControllerEditConstraintNames) {
  AnimationController controller;
  AddConstraint(controller, ReachConstraint());
  AddConstraint(controller, ReachConstraint());
  AddConstraint(controller, FeetConstraint());
  EXPECT_TRUE(controller.constraints[0].name == "Reach");
  EXPECT_TRUE(controller.constraints[1].name == "Reach 2");
  EXPECT_TRUE(controller.constraints[2].name == "Feet");
}

WIESEL_TEST(ControllerDraftNeverChangesWhatItHandedOut) {
  ControllerDraft draft;
  AnimationController saved = MakeAnimationController();
  draft.Open(saved);
  EXPECT_TRUE(draft.Publish() == nullptr);

  draft.data().layers[0].weight = 0.5f;
  draft.Touch();
  std::shared_ptr<AnimationController> first = draft.Publish();
  EXPECT_TRUE(first != nullptr);
  EXPECT_NEAR(first->layers[0].weight, 0.5f, 0.0f);
  // Once, and not again while nothing changes.
  EXPECT_TRUE(draft.Publish() == nullptr);

  draft.data().layers[0].weight = 0.25f;
  draft.Touch();
  std::shared_ptr<AnimationController> second = draft.Publish();
  EXPECT_TRUE(second != nullptr && second != first);
  EXPECT_NEAR(first->layers[0].weight, 0.5f, 0.0f);
  EXPECT_NEAR(second->layers[0].weight, 0.25f, 0.0f);

  // Moving a node is a change to save, but nothing to play.
  draft.TouchLayout();
  EXPECT_TRUE(draft.Publish() == nullptr);
}

WIESEL_TEST(ControllerDraftUndoAndDirty) {
  ControllerDraft draft;
  draft.Open(MakeAnimationController());
  EXPECT_TRUE(!draft.history().IsDirty());
  EXPECT_TRUE(!draft.Undo());

  // One drag over three frames.
  for (float weight : {0.9f, 0.8f, 0.7f}) {
    draft.data().layers[0].weight = weight;
    draft.Touch();
  }
  EXPECT_TRUE(draft.history().IsDirty());
  draft.Commit();
  AddLayer(draft.data());
  draft.Touch();
  draft.Commit();
  // Touched, but as it was: not a step.
  draft.Touch();
  draft.Commit();

  EXPECT_TRUE(draft.Undo());
  EXPECT_TRUE(draft.data().layers.size() == 1);
  EXPECT_NEAR(draft.data().layers[0].weight, 0.7f, 1e-6f);
  EXPECT_TRUE(draft.Publish() != nullptr);
  EXPECT_TRUE(draft.Undo());
  EXPECT_NEAR(draft.data().layers[0].weight, 1.0f, 1e-6f);
  EXPECT_TRUE(!draft.history().IsDirty());
  EXPECT_TRUE(!draft.Undo());

  EXPECT_TRUE(draft.Redo());
  EXPECT_TRUE(draft.history().IsDirty());
  draft.MarkSaved();
  EXPECT_TRUE(!draft.history().IsDirty());
  EXPECT_TRUE(draft.Redo());
  EXPECT_TRUE(!draft.Redo());
  EXPECT_TRUE(draft.history().IsDirty());

  draft.Revert();
  EXPECT_TRUE(!draft.history().IsDirty());
  EXPECT_TRUE(draft.data().layers.size() == 1);
  EXPECT_TRUE(draft.Undo());
  EXPECT_TRUE(draft.data().layers.size() == 2);
}

WIESEL_TEST(ControllerDraftOpensClean) {
  // A file without editor ids gets them without counting as changed.
  AnimationController saved = MakeAnimationController();
  saved.layers[0] = MakeLayer();
  for (AnimationState& state : saved.layers[0].states) {
    state.editor_id = -1;
  }
  ControllerDraft draft;
  draft.Open(saved);
  EXPECT_TRUE(!draft.history().IsDirty());
  EXPECT_TRUE(draft.data().layers[0].states[0].editor_id > 0);
}
