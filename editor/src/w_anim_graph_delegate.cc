//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "w_anim_graph_delegate.h"

#include <imgui.h>

#include "asset/w_asset_manager.h"
#include "ui/w_ui_style.h"
#include "util/imgui/imgui_lucide.h"
#include "w_anim_controller_edit.h"

namespace wiesel::editor {

namespace {

// Editor ids start at 1.
constexpr int kAnyStateNode = 0;
constexpr float kAnyStateGap = 190.0f;
constexpr float kNodeWidth = 110.0f;
constexpr unsigned int kAnyStateLink = IM_COL32(110, 140, 190, 200);
constexpr unsigned int kAnyStateTitle = IM_COL32(66, 84, 114, 255);

}  // namespace

std::string DescribeMotion(const Motion& motion) {
  if (motion.kind == MotionKind::Clip || motion.points.size() == 1) {
    const AssetMetadata* meta =
        motion.points.empty()
            ? nullptr
            : Engine::asset_manager().GetMetadata(motion.points[0].clip);
    return meta ? meta->name : "No clip";
  }
  return std::format("Blend of {} clips", motion.points.size());
}

void AnimGraphDelegate::Bind(AnimationLayer& layer, size_t index,
                             const AnimationPlayer* player) {
  layer_ = &layer;
  index_ = index;
  player_ = player;
  playing_node_ = player ? FindNodeByName(player->CurrentState(index)) : -1;
  if (layer.any_state_pos || any_state_position_) {
    return;
  }
  glm::vec2 corner = {kAnyStateGap, 0.0f};
  if (!layer.states.empty()) {
    corner = layer.states[0].editor_pos;
    for (const AnimationState& state : layer.states) {
      corner = glm::min(corner, state.editor_pos);
    }
  }
  any_state_position_ = corner - glm::vec2(kAnyStateGap, 0.0f);
}

void AnimGraphDelegate::Reset() {
  layer_ = nullptr;
  any_state_position_.reset();
  OnSelectionCleared();
  change_ = Change::None;
}

AnimGraphDelegate::Change AnimGraphDelegate::TakeChange() {
  return std::exchange(change_, Change::None);
}

int AnimGraphDelegate::FindNodeByName(const std::string& name) const {
  int32_t index = layer_->FindState(name);
  return index < 0 ? -1 : layer_->states[index].editor_id;
}

// --- Nodes ---

int AnimGraphDelegate::GetNodeCount() const {
  return static_cast<int>(layer_->states.size()) + 1;
}

int AnimGraphDelegate::GetNodeId(int index) const {
  return index == 0 ? kAnyStateNode : layer_->states[index - 1].editor_id;
}

const char* AnimGraphDelegate::GetNodeTitle(int node_id) const {
  const AnimationState* state = FindState(*layer_, node_id);
  return state ? state->name.c_str() : "Any State";
}

glm::vec2 AnimGraphDelegate::GetNodePosition(int node_id) const {
  const AnimationState* state = FindState(*layer_, node_id);
  return state ? state->editor_pos
               : layer_->any_state_pos.value_or(
                     any_state_position_.value_or(glm::vec2(0.0f)));
}

void AnimGraphDelegate::SetNodePosition(int node_id, glm::vec2 pos) {
  // Called every frame, moved or not.
  if (glm::distance(GetNodePosition(node_id), pos) < 0.01f) {
    return;
  }
  if (AnimationState* state = FindState(*layer_, node_id)) {
    state->editor_pos = pos;
  } else {
    layer_->any_state_pos = pos;
  }
  if (change_ == Change::None) {
    change_ = Change::Layout;
  }
}

bool AnimGraphDelegate::HasInputPin(int node_id) const {
  return node_id != kAnyStateNode;
}

bool AnimGraphDelegate::CanDeleteNode(int node_id) const {
  return node_id != kAnyStateNode;
}

unsigned int AnimGraphDelegate::GetNodeTitleColor(int node_id) const {
  return node_id == kAnyStateNode ? kAnyStateTitle : 0;
}

unsigned int AnimGraphDelegate::GetNodeOutline(int node_id) const {
  return node_id == playing_node_ ? ui::style::kPlayingColor : 0;
}

void AnimGraphDelegate::RenderNodeBody(int node_id) {
  const AnimationState* state = FindState(*layer_, node_id);
  if (!state) {
    ImGui::TextDisabled("Checked in every state");
    return;
  }
  const std::string motion = DescribeMotion(state->motion);
  ImGui::TextDisabled("%s", motion.c_str());
  // Not narrower than this, whatever the name of the clip.
  ImGui::SameLine(0.0f, 0.0f);
  ImGui::Dummy(
      ImVec2(std::max(kNodeWidth - ImGui::CalcTextSize(motion.c_str()).x, 0.0f),
             0.0f));
  if (state->speed != 1.0f || !state->speed_parameter.empty()) {
    ImGui::TextDisabled("Speed %.2f %s%s", state->speed,
                        state->speed_parameter.empty() ? "" : "x ",
                        state->speed_parameter.c_str());
  }
  if (layer_->default_state == state->name) {
    ImGui::TextUnformatted(ICON_LC_STAR " Default");
  }
  if (node_id == playing_node_) {
    // Fills up while the motion plays, once per round.
    float time = player_->StateTime(index_);
    ImGui::PushStyleColor(ImGuiCol_PlotHistogram, ui::style::kPlayingColor);
    ImGui::ProgressBar(time - std::floor(time), ImVec2(kNodeWidth, 4.0f), "");
    ImGui::PopStyleColor();
  }
}

void AnimGraphDelegate::RenderNodeMenu(int node_id) {
  const AnimationState* state = FindState(*layer_, node_id);
  if (state && ImGui::MenuItem("Make Default", nullptr, false,
                               layer_->default_state != state->name)) {
    layer_->default_state = state->name;
    change_ = Change::Data;
  }
}

// --- Links ---

int AnimGraphDelegate::GetLinkCount() const {
  return static_cast<int>(layer_->transitions.size());
}

int AnimGraphDelegate::GetLinkId(int index) const {
  return layer_->transitions[index].editor_id;
}

int AnimGraphDelegate::GetLinkFromPin(int link_id) const {
  const AnimationTransition* transition = FindTransition(*layer_, link_id);
  if (!transition) {
    return -1;
  }
  int node = transition->from_state.empty()
                 ? kAnyStateNode
                 : FindNodeByName(transition->from_state);
  return node < 0 ? -1 : node * 2 + 1;
}

int AnimGraphDelegate::GetLinkToPin(int link_id) const {
  const AnimationTransition* transition = FindTransition(*layer_, link_id);
  int node = transition ? FindNodeByName(transition->to_state) : -1;
  return node < 0 ? -1 : node * 2;
}

unsigned int AnimGraphDelegate::GetLinkColor(int link_id) const {
  const AnimationTransition* transition = FindTransition(*layer_, link_id);
  return transition && transition->from_state.empty() ? kAnyStateLink : 0;
}

// --- Editing ---

void AnimGraphDelegate::OnLinkCreated(int from_node_id, int to_node_id) {
  const AnimationState* from = FindState(*layer_, from_node_id);
  const AnimationState* to = FindState(*layer_, to_node_id);
  if (!to) {
    return;
  }
  AddTransition(*layer_, from ? from->name : "", to->name);
  change_ = Change::Data;
}

void AnimGraphDelegate::OnLinkDeleted(int link_id) {
  RemoveTransition(*layer_, link_id);
  change_ = Change::Data;
}

void AnimGraphDelegate::OnNodeDeleted(int node_id) {
  RemoveState(*layer_, node_id);
  change_ = Change::Data;
}

void AnimGraphDelegate::OnAddNode(const std::string& /*type*/,
                                  glm::vec2 position) {
  AddState(*layer_, position);
  change_ = Change::Data;
}

int AnimGraphDelegate::GetAddableNodeTypeCount() const {
  return 1;
}

const char* AnimGraphDelegate::GetAddableNodeType(int /*index*/) const {
  return "Add State";
}

const char* AnimGraphDelegate::GetHint() const {
  return layer_->states.empty() ? "Right-click to add a state" : nullptr;
}

// --- Selection ---

void AnimGraphDelegate::OnNodeSelected(int node_id) {
  selected_state_ = node_id == kAnyStateNode ? -1 : node_id;
  selected_transition_ = -1;
}

void AnimGraphDelegate::OnLinkSelected(int link_id) {
  selected_transition_ = link_id;
  selected_state_ = -1;
}

void AnimGraphDelegate::OnSelectionCleared() {
  selected_state_ = -1;
  selected_transition_ = -1;
}

}  // namespace wiesel::editor
