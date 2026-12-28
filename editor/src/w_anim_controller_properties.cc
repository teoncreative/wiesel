//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "w_anim_controller_properties.h"

#include <imgui.h>

#include "asset/w_asset_manager.h"
#include "ui/w_ui_field.h"
#include "ui/w_ui_list.h"
#include "ui/w_ui_section.h"
#include "ui/w_ui_style.h"
#include "util/imgui/imgui_lucide.h"
#include "w_anim_controller_edit.h"
#include "w_editor_asset_ui.h"

namespace wiesel::editor {

namespace {

using ui::field::BoolField;
using ui::field::EnumField;
using ui::field::FloatField;
using ui::field::PrefixLabel;
using ui::field::SliderField;
using ui::field::Vec3Field;

// A number that keeps to its limits, also when it is typed.
bool LimitedField(const char* label, float& value, float min, float max,
                  const char* format = "%.2f") {
  return FloatField(label, value, 0.01f, min, max, format,
                    ImGuiSliderFlags_AlwaysClamp);
}

bool ShareField(const char* label, float& value) {
  return SliderField(label, value, 0.0f, 1.0f);
}

// Picks a state of the layer, or none when `none_label` is set.
bool StateField(const char* label, std::string& name,
                const AnimationLayer& layer, const char* none_label) {
  const std::string id = PrefixLabel(label);
  const char* nothing = none_label ? none_label : "(None)";
  if (!ImGui::BeginCombo(id.c_str(), name.empty() ? nothing : name.c_str())) {
    return false;
  }
  std::string picked = name;
  if (none_label && ImGui::Selectable(none_label, name.empty())) {
    picked.clear();
  }
  for (const AnimationState& state : layer.states) {
    ImGui::PushID(state.editor_id);
    if (ImGui::Selectable(state.name.c_str(), state.name == name)) {
      picked = state.name;
    }
    ImGui::PopID();
  }
  ImGui::EndCombo();
  if (picked == name) {
    return false;
  }
  name = picked;
  return true;
}

// A weight and the parameter that multiplies it.
bool WeightFields(float& weight, std::string& parameter,
                  const AnimParameters& parameters) {
  bool changed = ShareField("Weight", weight);
  changed |= ParameterField("Times Parameter", parameter, parameters);
  FieldHint("Multiplies the weight, so that the game can fade it.");
  return changed;
}

std::string ClipName(AssetHandle clip) {
  const AssetMetadata* meta = Engine::asset_manager().GetMetadata(clip);
  return meta ? meta->name : "(No clip)";
}

// --- Motion ---

bool ClipMotionFields(Motion& motion) {
  MotionPoint point = motion.points.empty() ? MotionPoint() : motion.points[0];
  bool changed = AssetField("Clip", AssetType::AnimClip, point.clip);
  changed |= LimitedField("Clip Speed", point.speed, -10.0f, 10.0f);
  if (changed) {
    motion.points.resize(std::max<size_t>(motion.points.size(), 1));
    motion.points[0] = point;
  }
  if (motion.points.size() > 1) {
    ImGui::TextDisabled("%zu more clips do not play.",
                        motion.points.size() - 1);
    ImGui::SameLine();
    if (ImGui::SmallButton("Remove")) {
      motion.points.resize(1);
      changed = true;
    }
  }
  return changed;
}

bool PointFields(MotionPoint& point, bool is_line) {
  bool changed = AssetField("Clip", AssetType::AnimClip, point.clip);
  if (is_line) {
    changed |= FloatField("Position", point.at.x);
  } else {
    changed |= ImGui::DragFloat2(PrefixLabel("Position").c_str(), &point.at.x,
                                 0.01f, 0.0f, 0.0f, "%.3f");
  }
  FieldHint("Where the parameters are when this clip plays alone.");
  changed |= LimitedField("Clip Speed", point.speed, -10.0f, 10.0f);
  changed |= BoolField("Own Time", point.own_time);
  FieldHint(
      "Does not run through its loop together with the others. For a clip "
      "without steps, such as standing around.");
  return changed;
}

bool BlendMotionFields(AnimPropertiesContext& context, Motion& motion,
                       BlendFieldState& blend) {
  const bool is_line = motion.kind == MotionKind::Line;
  const AnimParameters& parameters = context.controller.parameters;
  bool changed = ParameterField(is_line ? "Parameter" : "Parameter X",
                                motion.parameter_x, parameters);
  if (!is_line) {
    changed |= ParameterField("Parameter Y", motion.parameter_y, parameters);
  }
  if (motion.kind == MotionKind::Directions) {
    ImGui::TextDisabled("Each clip sits at the velocity it moves with.");
  }

  std::vector<std::string> names;
  for (const MotionPoint& point : motion.points) {
    names.push_back(ClipName(point.clip));
  }
  std::optional<glm::vec2> live;
  if (context.player) {
    live = {context.player->Number(motion.parameter_x, 0.0f),
            context.player->Number(motion.parameter_y, 0.0f)};
  }
  changed |= BlendField("##blend", motion, blend, names,
                        BlendWeights(motion, blend.test), live);
  if (is_line) {
    ImGui::TextDisabled("Weights at %g", blend.test.x);
  } else {
    ImGui::TextDisabled("Weights at %g, %g", blend.test.x, blend.test.y);
  }
  FieldHint("Click or drag in the field to look at another place.");

  const std::vector<float> weights = BlendWeights(motion, blend.test);
  std::vector<ui::list::Row> rows;
  for (size_t i = 0; i < motion.points.size(); i++) {
    const glm::vec2& at = motion.points[i].at;
    rows.push_back({.label = names[i],
                    .note = is_line ? std::format("{:g}   {:3.0f}%", at.x,
                                                  weights[i] * 100)
                                    : std::format("{:g}, {:g}   {:3.0f}%", at.x,
                                                  at.y, weights[i] * 100),
                    .fill = weights[i]});
  }
  ui::list::Action action =
      ui::list::Sortable("MotionPoints", rows, blend.selected);
  if (action.clicked >= 0) {
    blend.selected = action.clicked;
  }
  if (action.from >= 0) {
    MoveEntry(motion.points, action.from, action.to);
    blend.selected = action.to;
    changed = true;
  }
  if (action.removed >= 0) {
    motion.points.erase(motion.points.begin() + action.removed);
    changed = true;
  }
  ImGui::Spacing();
  if (ImGui::Button(ICON_LC_PLUS " Add Clip")) {
    motion.points.push_back({.at = blend.test});
    blend.selected = static_cast<int>(motion.points.size()) - 1;
    changed = true;
  }
  FieldHint("At the place the weights are shown for.");

  if (blend.selected >= 0 &&
      blend.selected < static_cast<int>(motion.points.size())) {
    ImGui::Spacing();
    ImGui::PushID(blend.selected);
    changed |= PointFields(motion.points[blend.selected], is_line);
    ImGui::PopID();
  }
  return changed;
}

bool MotionFields(AnimPropertiesContext& context, Motion& motion,
                  BlendFieldState& blend) {
  bool changed = EnumField("Plays", motion.kind,
                           "One clip\0Blend on a line\0Blend in a plane\0"
                           "Blend by direction\0");
  FieldHint(
      "A blend mixes clips by one parameter, by two, or by a velocity around "
      "standing still.");
  changed |= motion.kind == MotionKind::Clip
                 ? ClipMotionFields(motion)
                 : BlendMotionFields(context, motion, blend);
  return changed;
}

// --- Transitions of a state ---

std::string DescribeConditions(const AnimationTransition& transition) {
  std::string text;
  if (transition.exit_time >= 0.0f) {
    text = std::format("after {:g}x", transition.exit_time);
  }
  for (const TransitionCondition& condition : transition.conditions) {
    text += (text.empty() ? "" : ", ") + condition.param_name;
  }
  return text;
}

// A popup with the states a new transition can go to or come from.
std::optional<std::string> PickState(const char* button,
                                     const AnimationLayer& layer) {
  std::optional<std::string> picked;
  ImGui::PushID(button);
  if (ImGui::Button(button)) {
    ImGui::OpenPopup("##states");
  }
  if (ImGui::BeginPopup("##states")) {
    for (const AnimationState& state : layer.states) {
      ImGui::PushID(state.editor_id);
      if (ImGui::MenuItem(state.name.c_str())) {
        picked = state.name;
      }
      ImGui::PopID();
    }
    ImGui::EndPopup();
  }
  ImGui::PopID();
  return picked;
}

bool TransitionList(const char* id, AnimPropertiesContext& context,
                    AnimationLayer& layer, const std::vector<int32_t>& ids,
                    const std::string& state, bool outgoing) {
  std::vector<ui::list::Row> rows;
  for (int32_t transition_id : ids) {
    const AnimationTransition& transition =
        *FindTransition(layer, transition_id);
    const bool from_any = transition.from_state.empty();
    ui::list::Row row;
    row.icon = from_any ? ICON_LC_ASTERISK : ICON_LC_ARROW_RIGHT;
    row.label = !outgoing                      ? "Any State"
                : transition.to_state == state ? "Itself"
                                               : transition.to_state;
    row.note = DescribeConditions(transition);
    rows.push_back(std::move(row));
  }
  const ui::list::Action action = ui::list::Sortable(id, rows, -1);
  if (action.clicked >= 0) {
    context.show_transition = ids[action.clicked];
  }
  if (action.removed >= 0) {
    RemoveTransition(layer, ids[action.removed]);
    return true;
  }
  // The order only means something between those that leave a state.
  if (action.from < 0 || !outgoing) {
    return false;
  }
  const bool earlier = action.to < action.from;
  for (int i = action.from; i != action.to; i += earlier ? -1 : 1) {
    MoveTransition(layer, state, ids[action.from], earlier);
  }
  return true;
}

bool StateTransitions(AnimPropertiesContext& context, AnimationLayer& layer,
                      const std::string& state) {
  bool changed = false;
  ui::section::BeginSection("Goes To", ICON_LC_ARROW_RIGHT);
  if (TransitionList("Outgoing", context, layer, TransitionsOutOf(layer, state),
                     state, true)) {
    changed = true;
  }
  ImGui::Spacing();
  if (std::optional<std::string> to =
          PickState(ICON_LC_PLUS " Transition To", layer)) {
    context.show_transition = AddTransition(layer, state, *to);
    changed = true;
  }
  FieldHint(
      "The first one in the list whose conditions hold is taken. Drag to "
      "change the order. Those with a star count in every state.");
  EndPaddedSection();

  ui::section::BeginSection("From Any State", ICON_LC_ASTERISK);
  std::vector<int32_t> from_any;
  for (const AnimationTransition& transition : layer.transitions) {
    if (transition.from_state.empty() && transition.to_state == state) {
      from_any.push_back(transition.editor_id);
    }
  }
  if (TransitionList("FromAny", context, layer, from_any, state, false)) {
    changed = true;
  }
  ImGui::Spacing();
  if (ImGui::Button(ICON_LC_PLUS " From Any State")) {
    context.show_transition = AddTransition(layer, "", state);
    changed = true;
  }
  FieldHint("Goes here no matter which state the layer is in.");
  EndPaddedSection();
  return changed;
}

// --- Conditions ---

bool ConditionValue(TransitionCondition& condition) {
  const float operator_width = ImGui::GetFontSize() * 3.5f;
  bool changed = false;
  if (condition.param_type == AnimParamType::Trigger) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("is set");
    return false;
  }
  if (condition.param_type == AnimParamType::Bool) {
    // Both ways to say no show as one.
    int value =
        condition.value.b == (condition.op != ConditionOp::NotEquals) ? 0 : 1;
    ImGui::SetNextItemWidth(operator_width + ImGui::GetFrameHeight());
    if (ImGui::Combo("##value", &value, "is on\0is off\0")) {
      condition.op = ConditionOp::Equals;
      condition.value.b = value == 0;
      changed = true;
    }
    return changed;
  }
  int index = static_cast<int>(condition.op);
  ImGui::SetNextItemWidth(operator_width);
  if (ImGui::Combo("##operator", &index, "==\0!=\0>\0<\0")) {
    condition.op = static_cast<ConditionOp>(index);
    changed = true;
  }
  ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
  ImGui::SetNextItemWidth(-ImGui::GetFrameHeight() -
                          ImGui::GetStyle().ItemInnerSpacing.x);
  if (condition.param_type == AnimParamType::Int) {
    changed |= ImGui::DragInt("##number", &condition.value.i, 0.1f);
  } else {
    changed |= ImGui::DragFloat("##number", &condition.value.f, 0.01f);
  }
  return changed;
}

// The entries of a list of parameters. Returns the one that was clicked.
const std::string* ParameterItems(const AnimParameters& parameters,
                                  const std::string& current) {
  const std::string* picked = nullptr;
  for (const auto& [name, parameter] : parameters) {
    ImGui::PushID(name.c_str());
    if (ImGui::Selectable(name.c_str(), name == current)) {
      picked = &name;
    }
    ImGui::PopID();
    ImGui::SameLine();
    ImGui::TextDisabled("%s", ParameterTypeName(parameter.type));
  }
  return picked;
}

bool ConditionRow(TransitionCondition& condition,
                  const AnimParameters& parameters) {
  bool changed = false;
  auto it = parameters.find(condition.param_name);
  const char* mistake =
      it == parameters.end()
          ? "There is no parameter of this name any more, so this never holds."
      : it->second.type != condition.param_type
          ? "The parameter has another type now. Pick it again."
          : nullptr;
  std::string label = condition.param_name;
  if (mistake) {
    label += " " ICON_LC_TRIANGLE_ALERT;
    ImGui::PushStyleColor(ImGuiCol_Text, ui::style::kLogWarnColor);
  }
  ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.42f);
  const bool open = ImGui::BeginCombo("##parameter", label.c_str());
  if (mistake) {
    ImGui::PopStyleColor();
  }
  if (open) {
    if (const std::string* picked =
            ParameterItems(parameters, condition.param_name)) {
      SetConditionParameter(condition, *picked, parameters.at(*picked).type);
      changed = true;
    }
    ImGui::EndCombo();
  } else if (mistake) {
    FieldHint(mistake);
  }
  ImGui::SameLine(0.0f, ImGui::GetStyle().ItemInnerSpacing.x);
  changed |= ConditionValue(condition);
  return changed;
}

bool ConditionList(std::vector<TransitionCondition>& conditions,
                   const AnimParameters& parameters) {
  bool changed = false;
  const float size = ImGui::GetFrameHeight();
  for (size_t i = 0; i < conditions.size(); i++) {
    ImGui::PushID(static_cast<int>(i));
    changed |= ConditionRow(conditions[i], parameters);
    ImGui::SameLine();
    ImGui::SetCursorPosX(ImGui::GetContentRegionMax().x - size);
    if (ImGui::Button(ICON_LC_X, ImVec2(size, size))) {
      conditions.erase(conditions.begin() + static_cast<ptrdiff_t>(i));
      changed = true;
      i--;
    }
    ImGui::PopID();
  }
  ImGui::BeginDisabled(parameters.empty());
  if (ImGui::Button(ICON_LC_PLUS " Add Condition")) {
    ImGui::OpenPopup("##parameters");
  }
  ImGui::EndDisabled();
  FieldHint(parameters.empty() ? "Add a parameter first."
                               : "All of them have to hold.");
  if (ImGui::BeginPopup("##parameters")) {
    if (const std::string* picked = ParameterItems(parameters, "")) {
      TransitionCondition& condition = conditions.emplace_back();
      SetConditionParameter(condition, *picked, parameters.at(*picked).type);
      changed = true;
      ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
  }
  return changed;
}

// --- Constraints ---

bool TurnFields(AnimPropertiesContext& context, TurnConstraint& turn) {
  bool changed =
      ParameterField("Angle", turn.parameter, context.controller.parameters);
  FieldHint("A parameter in degrees.");
  changed |= FloatField("Scale", turn.scale);
  changed |= Vec3Field("Axis", turn.axis, 0.01f, "%.2f");
  FieldHint("In the space of the model. 0, 1, 0 turns around the up axis.");
  ImGui::SeparatorText("Bones");
  // Weights below 0 turn back what a bone above turned.
  changed |= BoneListField("bones", turn.bones, context.rig, -1.0f, 1.0f);
  float sum = 0.0f;
  for (const BoneWeight& bone : turn.bones) {
    sum += bone.weight;
  }
  if (!turn.bones.empty()) {
    // Not -0.00.
    ImGui::TextDisabled("All together %.2f",
                        std::abs(sum) < 0.005f ? 0.0f : sum);
    FieldHint(
        "What is turned at the end of a chain. With 0 the bones after it keep "
        "facing where they did.");
  }
  return changed;
}

bool ReachFields(AnimPropertiesContext& context, ReachConstraint& reach) {
  bool changed = BoneField("Bone", reach.bone, context.rig, "Hand or foot");
  FieldHint("The two bones above it bend.");
  changed |= BoneField("Target", reach.target, context.rig, "Set by a script");
  changed |= Vec3Field("Position", reach.position, 0.01f, "%.2f");
  FieldHint("From the target, in its space.");
  changed |= Vec3Field("Rotation", reach.rotation, 0.5f, "%.2f");
  changed |= ShareField("Turn Like Target", reach.rotation_weight);
  changed |= ShareField("Forearm Twist", reach.twist);
  FieldHint("How much of that turn the forearm takes over from the wrist.");
  changed |= Vec3Field("Elbow Towards", reach.pole, 0.01f, "%.2f");
  FieldHint(
      "Where the elbow or knee points, in the space of the model. Zero keeps "
      "the side the animation bends it to.");
  return changed;
}

bool FeetFields(AnimPropertiesContext& context, FeetConstraint& feet) {
  const AnimParameters& parameters = context.controller.parameters;
  bool changed = BoolField("Above Ground", feet.stay_above_ground);
  changed |= ParameterField("Stride", feet.stride_parameter, parameters,
                            "(As animated)");
  FieldHint("The length of a step next to the one in the motion.");
  changed |= ParameterField("Heading", feet.heading_parameter, parameters,
                            "(Forward)");
  FieldHint("The way the steps go, in degrees around the up axis.");
  ImGui::SeparatorText("Feet");
  changed |= BoneListField("bones", feet.bones, context.rig);
  return changed;
}

bool ClothFields(AnimPropertiesContext& context, ClothConstraint& cloth) {
  bool changed = LimitedField("Stiffness", cloth.stiffness, 0.0f, 2000.0f);
  FieldHint(
      "How strongly it goes back to its shape. Four times as much swings twice "
      "as fast.");
  changed |= LimitedField("Damping", cloth.damping, 0.0f, 60.0f);
  FieldHint("How fast swinging calms down.");
  changed |= LimitedField("Air", cloth.air, 0.0f, 60.0f);
  FieldHint("How much it stays behind a body that moves.");
  changed |= ShareField("Inertia", cloth.inertia);
  FieldHint(
      "How much it feels of the way the whole character goes and turns. The "
      "animation is always felt.");
  changed |= LimitedField("Swing", cloth.swing, 0.0f, 180.0f);
  FieldHint(
      "How far it may turn away from its shape, in degrees. Only the body "
      "pushes it further.");
  changed |= BoolField("Closed", cloth.closed);
  FieldHint("The last strand is a neighbor of the first, as in a skirt.");
  ImGui::SeparatorText("Strands");
  changed |= BoneListField("strands", cloth.strands, context.rig);
  FieldHint("The first bone of each. Neighbors in the list hold together.");
  ImGui::SeparatorText("Body");
  FieldHint("What pushes it away.");
  for (size_t i = 0; i < cloth.bodies.size(); i++) {
    ClothConstraint::Body& body = cloth.bodies[i];
    ImGui::PushID(static_cast<int>(i));
    changed |= BoneField("From", body.from, context.rig, "Pick a bone");
    changed |= BoneField("To", body.to, context.rig, "Pick a bone");
    changed |= LimitedField("Radius", body.radius, 0.0f, 10.0f, "%.3f");
    changed |= LimitedField("End Radius", body.end_radius, 0.0f, 10.0f, "%.3f");
    const bool removed = ImGui::Button(ICON_LC_X " Remove");
    ImGui::Separator();
    ImGui::PopID();
    if (removed) {
      cloth.bodies.erase(cloth.bodies.begin() + static_cast<ptrdiff_t>(i));
      changed = true;
      i--;
    }
  }
  if (ImGui::Button(ICON_LC_PLUS " Add Body Part")) {
    cloth.bodies.emplace_back();
    changed = true;
  }
  return changed;
}

}  // namespace

bool LayerProperties(AnimPropertiesContext& context, size_t index) {
  AnimationController& controller = context.controller;
  AnimationLayer& layer = controller.layers[index];
  const AnimParameters& parameters = controller.parameters;
  bool changed = false;

  ui::section::BeginSection("Layer", ICON_LC_LAYERS);
  ImGui::PushID(static_cast<int>(index));
  std::optional<std::string> name =
      NameField("Name", layer.name, [&controller](const std::string& taken) {
        return controller.FindLayer(taken) >= 0;
      });
  if (name) {
    changed |= RenameLayer(controller, index, *name);
  }
  changed |= EnumField("Mode", layer.mode, "Override\0Additive\0");
  FieldHint(
      "Override replaces what the layers below made. Additive adds how far "
      "its motion goes from its first frame.");
  changed |= BoolField("Model Space", layer.model_space);
  FieldHint(
      "Bones turn as in the motion no matter how the layers below turn the "
      "bones above them. Keeps aiming arms steady over a running body.");
  changed |= WeightFields(layer.weight, layer.weight_parameter, parameters);
  changed |= StateField("Starts In", layer.default_state, layer, nullptr);
  EndPaddedSection();

  ui::section::BeginSection("Bone Mask", ICON_LC_BONE);
  if (layer.mask.empty()) {
    ImGui::TextDisabled("The whole body");
  }
  changed |= BoneListField("mask", layer.mask, context.rig, 0.0f, 1.0f);
  FieldHint(
      "Each bone counts with everything below it, until there is an entry "
      "further down.");
  ImGui::PopID();
  EndPaddedSection();
  return changed;
}

bool StateProperties(AnimPropertiesContext& context, AnimationLayer& layer,
                     AnimationState& state, BlendFieldState& blend) {
  bool changed = false;
  // Belongs to this state, so that a field that is left by selecting another
  // one does not write there.
  ImGui::PushID(state.editor_id);
  ui::section::BeginSection("State", ICON_LC_SQUARE_PLAY);
  std::optional<std::string> name =
      NameField("Name", state.name, [&layer](const std::string& taken) {
        return layer.FindState(taken) >= 0;
      });
  if (name) {
    changed |= RenameState(layer, state.editor_id, *name);
  }
  changed |= LimitedField("Speed", state.speed, -10.0f, 10.0f);
  changed |= ParameterField("Times Parameter", state.speed_parameter,
                            context.controller.parameters);
  FieldHint("Multiplies the speed.");
  bool is_default = layer.default_state == state.name;
  ImGui::BeginDisabled(is_default);
  if (BoolField("Default", is_default)) {
    layer.default_state = state.name;
    changed = true;
  }
  ImGui::EndDisabled();
  FieldHint("The layer starts in this state.");
  EndPaddedSection();

  ui::section::BeginSection("Motion", ICON_LC_FILM);
  changed |= MotionFields(context, state.motion, blend);
  EndPaddedSection();

  // By value, the list may change under it.
  const std::string current = state.name;
  changed |= StateTransitions(context, layer, current);
  ImGui::PopID();
  return changed;
}

bool TransitionProperties(AnimPropertiesContext& context, AnimationLayer& layer,
                          AnimationTransition& transition) {
  bool changed = false;
  ImGui::PushID(transition.editor_id);
  ui::section::BeginSection("Transition", ICON_LC_ARROW_RIGHT);
  changed |= StateField("From", transition.from_state, layer, "Any State");
  changed |= StateField("To", transition.to_state, layer, nullptr);
  changed |=
      LimitedField("Blend", transition.blend_duration, 0.0f, 10.0f, "%.2f s");
  bool has_exit_time = transition.exit_time >= 0.0f;
  if (BoolField("Exit Time", has_exit_time)) {
    transition.exit_time = has_exit_time ? 1.0f : -1.0f;
    changed = true;
  }
  FieldHint("Waits until the motion has played this often.");
  if (has_exit_time) {
    changed |= LimitedField("Rounds", transition.exit_time, 0.0f, 100.0f);
    FieldHint("1 is once to its end.");
  }
  changed |= BoolField("Keep Time", transition.keep_time);
  FieldHint(
      "Goes on at the same place of the loop, as between two kinds of "
      "walking.");
  EndPaddedSection();

  ui::section::BeginSection("Conditions", ICON_LC_LIST_CHECKS);
  changed |=
      ConditionList(transition.conditions, context.controller.parameters);
  const bool has_trigger =
      std::ranges::contains(transition.conditions, AnimParamType::Trigger,
                            &TransitionCondition::param_type);
  if (transition.from_state == transition.to_state && !has_trigger) {
    Warning("Starting a state over needs a trigger.");
  } else if (transition.conditions.empty() && !has_exit_time) {
    Warning("Without a condition or an exit time this is taken at once.");
  }
  EndPaddedSection();
  ImGui::PopID();
  return changed;
}

bool ConstraintProperties(AnimPropertiesContext& context,
                          RigConstraint& constraint) {
  AnimationController& controller = context.controller;
  bool changed = false;
  ImGui::PushID(&constraint);
  ui::section::BeginSection(ConstraintTypeName(constraint), ICON_LC_BONE);
  std::optional<std::string> name = NameField(
      "Name", constraint.name, [&controller](const std::string& taken) {
        return std::ranges::contains(controller.constraints, taken,
                                     &RigConstraint::name);
      });
  if (name) {
    constraint.name = *name;
    changed = true;
  }
  changed |= WeightFields(constraint.weight, constraint.weight_parameter,
                          controller.parameters);
  EndPaddedSection();

  ui::section::BeginSection("Settings", ICON_LC_SLIDERS_HORIZONTAL);
  if (auto* turn = std::get_if<TurnConstraint>(&constraint.settings)) {
    changed |= TurnFields(context, *turn);
  } else if (auto* reach = std::get_if<ReachConstraint>(&constraint.settings)) {
    changed |= ReachFields(context, *reach);
  } else if (auto* feet = std::get_if<FeetConstraint>(&constraint.settings)) {
    changed |= FeetFields(context, *feet);
  } else {
    changed |=
        ClothFields(context, std::get<ClothConstraint>(constraint.settings));
  }
  EndPaddedSection();
  ImGui::PopID();
  return changed;
}

}  // namespace wiesel::editor
