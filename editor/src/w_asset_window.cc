//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "w_asset_window.h"

#include <imgui.h>

#include "asset/w_asset_manager.h"
#include "util/imgui/imgui_lucide.h"

namespace wiesel::editor {

namespace {

constexpr const char* kUnsavedPopup = "Unsaved Changes";

const char* NameOf(AssetHandle handle) {
  const AssetMetadata* meta = Engine::asset_manager().GetMetadata(handle);
  return meta ? meta->name.c_str() : "";
}

bool ToolButton(const char* label, const char* tooltip, bool enabled) {
  ImGui::SameLine();
  ImGui::BeginDisabled(!enabled);
  const bool clicked = ImGui::Button(label);
  ImGui::EndDisabled();
  if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
    ImGui::SetTooltip("%s", tooltip);
  }
  return clicked;
}

}  // namespace

AssetWindowAction AssetWindowToolbar(const char* icon, AssetHandle handle,
                                     const SnapshotHistory& history) {
  ImGui::AlignTextToFramePadding();
  ImGui::TextDisabled("%s", icon);
  ImGui::SameLine();
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted(NameOf(handle));
  if (history.IsDirty()) {
    ImGui::SameLine();
    ImGui::TextDisabled("*");
  }

  constexpr const char* kUndo = ICON_LC_UNDO_2 "##undo";
  constexpr const char* kRedo = ICON_LC_REDO_2 "##redo";
  const ImGuiStyle& style = ImGui::GetStyle();
  float width = 0.0f;
  for (const char* label : {kUndo, kRedo, "Revert", "Save"}) {
    width += ImGui::CalcTextSize(label, nullptr, true).x +
             style.FramePadding.x * 2.0f + style.ItemSpacing.x;
  }
  ImGui::SameLine();
  const float space = ImGui::GetContentRegionAvail().x - width;
  ImGui::Dummy(ImVec2(std::max(space, 0.0f), 0.0f));

  AssetWindowAction action = AssetWindowAction::None;
  if (ToolButton(kUndo, "Undo (Ctrl+Z)", history.CanUndo())) {
    action = AssetWindowAction::Undo;
  }
  if (ToolButton(kRedo, "Redo (Ctrl+Y)", history.CanRedo())) {
    action = AssetWindowAction::Redo;
  }
  if (ToolButton("Revert", "Back to the saved file", history.IsDirty())) {
    action = AssetWindowAction::Revert;
  }
  if (ToolButton("Save", "Save (Ctrl+S)", true)) {
    action = AssetWindowAction::Save;
  }
  return action;
}

AssetWindowAction AssetWindowShortcut() {
  if (ImGui::GetIO().WantTextInput) {
    return AssetWindowAction::None;
  }
  if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z) ||
      ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Y)) {
    return AssetWindowAction::Redo;
  }
  if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Z)) {
    return AssetWindowAction::Undo;
  }
  if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S)) {
    return AssetWindowAction::Save;
  }
  return AssetWindowAction::None;
}

UnsavedAnswer UnsavedChangesPopup(bool open, AssetHandle handle) {
  if (open) {
    ImGui::OpenPopup(kUnsavedPopup);
  }
  if (!ImGui::BeginPopupModal(kUnsavedPopup, nullptr,
                              ImGuiWindowFlags_AlwaysAutoResize)) {
    return UnsavedAnswer::None;
  }
  ImGui::Text("'%s' has unsaved changes.", NameOf(handle));
  ImGui::Spacing();
  UnsavedAnswer answer = UnsavedAnswer::None;
  if (ImGui::Button("Save")) {
    answer = UnsavedAnswer::Save;
  }
  ImGui::SameLine();
  if (ImGui::Button("Discard")) {
    answer = UnsavedAnswer::Discard;
  }
  ImGui::SameLine();
  if (ImGui::Button("Cancel")) {
    answer = UnsavedAnswer::Cancel;
  }
  if (answer != UnsavedAnswer::None) {
    ImGui::CloseCurrentPopup();
  }
  ImGui::EndPopup();
  return answer;
}

}  // namespace wiesel::editor
