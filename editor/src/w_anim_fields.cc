//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "w_anim_fields.h"

#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>

#include "rendering/w_mesh.h"
#include "ui/w_ui_field.h"
#include "ui/w_ui_section.h"
#include "ui/w_ui_style.h"
#include "util/imgui/imgui_lucide.h"

namespace wiesel::editor {

namespace {

using ui::field::PrefixLabel;

constexpr float kPickerWidth = 300.0f;
constexpr float kPickerHeight = 320.0f;
constexpr float kDepthIndent = 10.0f;
constexpr const char* kPicker = "##picker";

// Colors the text of the next item for a name that leads nowhere.
class MissingText {
 public:
  explicit MissingText(bool missing) : missing_(missing) {
    if (missing_) {
      ImGui::PushStyleColor(ImGuiCol_Text, ui::style::kLogWarnColor);
    }
  }

  ~MissingText() {
    if (missing_) {
      ImGui::PopStyleColor();
    }
  }

 private:
  bool missing_;
};

// The nodes `search` leaves, as a tree. Returns the one that was clicked, or
// the first one when `take_first` is set.
std::string PickNode(const std::string& search, bool take_first,
                     const std::string& current, const RigNodes& rig) {
  std::string picked;
  ImGuiTextFilter filter(search.c_str());
  for (size_t i = 0; i < rig.nodes.size(); i++) {
    const RigNodes::Node& node = rig.nodes[i];
    if (!filter.PassFilter(node.name.c_str())) {
      continue;
    }
    if (take_first && picked.empty()) {
      picked = node.name;
    }
    // The tree only makes sense while nothing in between is left out.
    float indent = search.empty() ? kDepthIndent * node.depth : 0.0f;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + indent);
    ImGui::PushID(static_cast<int>(i));
    ImGui::PushStyleColor(
        ImGuiCol_Text,
        ImGui::GetStyleColorVec4(node.is_bone ? ImGuiCol_Text
                                              : ImGuiCol_TextDisabled));
    if (ImGui::Selectable(node.name.c_str(), node.name == current)) {
      picked = node.name;
    }
    ImGui::PopStyleColor();
    ImGui::PopID();
  }
  return picked;
}

// The popup to pick a bone, opened under the id kPicker.
bool BonePicker(std::string& bone, const RigNodes& rig) {
  if (!ImGui::BeginPopup(kPicker)) {
    return false;
  }
  static std::string search;
  if (ImGui::IsWindowAppearing()) {
    search.clear();
    ImGui::SetKeyboardFocusHere();
  }
  ImGui::SetNextItemWidth(kPickerWidth);
  bool entered =
      ImGui::InputTextWithHint("##search", ICON_LC_SEARCH " Name of a bone",
                               &search, ImGuiInputTextFlags_EnterReturnsTrue);

  std::string picked;
  if (rig.nodes.empty()) {
    ImGui::PushTextWrapPos(kPickerWidth);
    ImGui::TextDisabled(
        "Type a name and press Enter. With a preview model at the top of the "
        "window its bones are listed here.");
    ImGui::PopTextWrapPos();
  } else {
    if (ImGui::BeginChild("##nodes", ImVec2(kPickerWidth, kPickerHeight))) {
      picked = PickNode(search, entered, bone, rig);
    }
    ImGui::EndChild();
  }
  // A name the model does not have is fine too.
  if (entered && picked.empty()) {
    picked = search;
  }
  if (!picked.empty()) {
    ImGui::CloseCurrentPopup();
  }
  ImGui::EndPopup();
  if (picked.empty() || picked == bone) {
    return false;
  }
  bone = picked;
  return true;
}

// Text and the button of the picker, `width` wide together.
bool BoneInput(std::string& bone, const RigNodes& rig, const char* hint,
               float width) {
  const float button = ImGui::GetFrameHeight();
  const float gap = ImGui::GetStyle().ItemInnerSpacing.x;
  const bool missing = rig.IsMissing(bone);
  bool changed = false;
  ImGui::SetNextItemWidth(width - button - gap);
  {
    MissingText text(missing);
    changed = ImGui::InputTextWithHint("##bone", hint, &bone);
  }
  if (missing) {
    FieldHint("The preview model has no such node.");
  }
  ImGui::SameLine(0.0f, gap);
  if (ImGui::Button(ICON_LC_BONE, ImVec2(button, button))) {
    ImGui::OpenPopup(kPicker);
  }
  return BonePicker(bone, rig) || changed;
}

bool RemoveButton() {
  const float size = ImGui::GetFrameHeight();
  return ImGui::Button(ICON_LC_X, ImVec2(size, size));
}

std::string& NameOf(BoneWeight& bone) {
  return bone.bone;
}

std::string& NameOf(std::string& bone) {
  return bone;
}

template <typename Bone>
bool BoneList(const char* id, std::vector<Bone>& bones, const RigNodes& rig,
              float min, float max) {
  constexpr bool kWeighted = std::is_same_v<Bone, BoneWeight>;
  const float gap = ImGui::GetStyle().ItemInnerSpacing.x;
  const float remove = ImGui::GetFrameHeight() + gap;
  const float weight = kWeighted ? ImGui::GetFontSize() * 4.0f + gap : 0.0f;
  bool changed = false;
  ImGui::PushID(id);
  for (size_t i = 0; i < bones.size(); i++) {
    ImGui::PushID(static_cast<int>(i));
    float width = ImGui::GetContentRegionAvail().x - weight - remove;
    changed |= BoneInput(NameOf(bones[i]), rig, "Bone", width);
    if constexpr (kWeighted) {
      ImGui::SameLine(0.0f, gap);
      ImGui::SetNextItemWidth(weight - gap);
      changed |= ImGui::DragFloat("##weight", &bones[i].weight, 0.01f, min, max,
                                  "%.2f");
      FieldHint("Weight");
    }
    ImGui::SameLine(0.0f, gap);
    if (RemoveButton()) {
      bones.erase(bones.begin() + static_cast<ptrdiff_t>(i));
      changed = true;
      i--;
    }
    ImGui::PopID();
  }
  if (ImGui::Button(ICON_LC_PLUS " Add Bone")) {
    ImGui::OpenPopup(kPicker);
  }
  std::string added;
  if (BonePicker(added, rig)) {
    NameOf(bones.emplace_back()) = added;
    changed = true;
  }
  ImGui::PopID();
  return changed;
}

}  // namespace

bool RigNodes::IsMissing(const std::string& name) const {
  return !name.empty() && !nodes.empty() && !names.contains(name);
}

RigNodes RigNodes::From(const Model& model) {
  RigNodes rig;
  const std::vector<NodeInfo>& nodes = model.node_hierarchy.nodes;
  std::vector<std::vector<int32_t>> children(nodes.size());
  std::vector<int32_t> open;
  for (size_t i = nodes.size(); i-- > 0;) {
    int32_t parent = nodes[i].parent_index;
    (parent < 0 ? open : children[parent]).push_back(static_cast<int32_t>(i));
  }
  // Depth first, so that the list reads as a tree.
  std::vector<int> depths(nodes.size(), 0);
  while (!open.empty()) {
    int32_t index = open.back();
    open.pop_back();
    const std::string& name = nodes[index].name;
    rig.nodes.push_back(
        {name, depths[index], model.skeleton.FindBone(name) >= 0});
    rig.names.insert(name);
    for (int32_t child : children[index]) {
      depths[child] = depths[index] + 1;
      open.push_back(child);
    }
  }
  return rig;
}

const char* ParameterTypeName(AnimParamType type) {
  constexpr const char* kNames[] = {"Bool", "Int", "Float", "Trigger"};
  return kNames[static_cast<size_t>(type)];
}

const char* ParameterTypeIcon(AnimParamType type) {
  constexpr const char* kIcons[] = {ICON_LC_TOGGLE_LEFT, ICON_LC_HASH,
                                    ICON_LC_SLIDERS_HORIZONTAL, ICON_LC_ZAP};
  return kIcons[static_cast<size_t>(type)];
}

void EndPaddedSection() {
  ImGui::Dummy(ImVec2(0.0f, ImGui::GetStyle().ItemSpacing.y));
  ui::section::EndSection();
}

void FieldHint(const char* text) {
  if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort |
                           ImGuiHoveredFlags_AllowWhenDisabled)) {
    ImGui::SetTooltip("%s", text);
  }
}

void Warning(const std::string& text) {
  ImGui::PushStyleColor(ImGuiCol_Text, ui::style::kLogWarnColor);
  ImGui::TextWrapped(ICON_LC_TRIANGLE_ALERT " %s", text.c_str());
  ImGui::PopStyleColor();
}

std::optional<std::string> NameInput(const char* id, const std::string& name,
                                     const NameCheck& is_taken) {
  std::string text = name;
  ImGui::InputText(id, &text);
  const bool finished = ImGui::IsItemDeactivatedAfterEdit();
  if (text == name) {
    return std::nullopt;
  }
  if (text.empty() || is_taken(text)) {
    ImGui::SetTooltip(text.empty() ? "It needs a name."
                                   : "There is another one of this name.");
    return std::nullopt;
  }
  return finished ? std::optional(text) : std::nullopt;
}

std::optional<std::string> NameField(const char* label, const std::string& name,
                                     const NameCheck& is_taken) {
  return NameInput(PrefixLabel(label).c_str(), name, is_taken);
}

bool ParameterField(const char* label, std::string& name,
                    const AnimParameters& parameters, const char* none_label) {
  const bool missing = !name.empty() && !parameters.contains(name);
  const std::string id = PrefixLabel(label);
  bool open = false;
  {
    MissingText text(missing);
    open = ImGui::BeginCombo(
        id.c_str(), missing        ? (name + " " ICON_LC_TRIANGLE_ALERT).c_str()
                    : name.empty() ? none_label
                                   : name.c_str());
  }
  if (missing && !open) {
    FieldHint("There is no parameter of this name any more.");
  }
  if (!open) {
    return false;
  }
  bool changed = false;
  if (ImGui::Selectable(none_label, name.empty())) {
    changed = !name.empty();
    name.clear();
  }
  for (const auto& [option, parameter] : parameters) {
    // A trigger is gone after one frame.
    if (parameter.type == AnimParamType::Trigger) {
      continue;
    }
    if (ImGui::Selectable(option.c_str(), option == name)) {
      changed = option != name;
      name = option;
    }
    ImGui::SameLine();
    ImGui::TextDisabled("%s", ParameterTypeName(parameter.type));
  }
  ImGui::EndCombo();
  return changed;
}

bool BoneField(const char* label, std::string& bone, const RigNodes& rig,
               const char* none_label) {
  PrefixLabel(label);
  ImGui::PushID(label);
  bool changed =
      BoneInput(bone, rig, none_label, ImGui::GetContentRegionAvail().x);
  ImGui::PopID();
  return changed;
}

bool BoneListField(const char* id, std::vector<BoneWeight>& bones,
                   const RigNodes& rig, float min, float max) {
  return BoneList(id, bones, rig, min, max);
}

bool BoneListField(const char* id, std::vector<std::string>& bones,
                   const RigNodes& rig) {
  return BoneList(id, bones, rig, 0.0f, 0.0f);
}

}  // namespace wiesel::editor
