//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "w_anim_controller_editor.h"

#include <imgui.h>

#include "animation/w_animation_controller_serializer.h"
#include "asset/w_asset_manager.h"
#include "asset/w_asset_registry.h"
#include "rendering/w_mesh.h"
#include "rendering/w_mesh_renderer.h"
#include "scene/w_scene_manager.h"
#include "ui/w_ui_layout.h"
#include "ui/w_ui_list.h"
#include "ui/w_ui_section.h"
#include "util/imgui/imgui_lucide.h"
#include "w_editor_asset_ui.h"

namespace wiesel::editor {

namespace {

constexpr const char* kWindow =
    ICON_LC_GIT_BRANCH "  Animation Controller###AnimControllerEditor";

// The default a parameter starts with, in a row of its own.
bool ParameterValue(AnimParam& parameter) {
  switch (parameter.type) {
    case AnimParamType::Bool:
      return ImGui::Checkbox("##value", &parameter.b);
    case AnimParamType::Int:
      return ImGui::DragInt("##value", &parameter.i, 0.1f);
    case AnimParamType::Float:
      return ImGui::DragFloat("##value", &parameter.f, 0.01f);
    case AnimParamType::Trigger:
      ImGui::TextDisabled("Trigger");
      break;
  }
  return false;
}

const char* ConstraintIcon(const RigConstraint& constraint) {
  constexpr const char* kIcons[] = {ICON_LC_ROTATE_3D, ICON_LC_HAND,
                                    ICON_LC_FOOTPRINTS};
  return kIcons[constraint.settings.index()];
}

// The model of the first skinned mesh that hangs on a rig.
AssetHandle SkinnedModelOf(entt::registry& registry, entt::entity rig) {
  for (auto [entity, mesh] :
       registry.view<SkinnedMeshRendererComponent>().each()) {
    if (mesh.skeleton_root == rig && mesh.model_handle.IsValid()) {
      return mesh.model_handle;
    }
  }
  return {};
}

}  // namespace

// --- Asset ---

void AnimControllerEditor::Open(AssetHandle handle) {
  if (open_ && handle == handle_) {
    ImGui::SetWindowFocus(kWindow);
    return;
  }
  if (open_ && draft_.history().IsDirty()) {
    pending_open_ = handle;
    confirm_close_ = true;
    return;
  }
  auto controller =
      Engine::asset_manager().LoadAndGet<AnimationController>(handle);
  if (!controller) {
    LOG_ERROR("Could not open animation controller {}", handle.ToString());
    return;
  }
  CloseNow();
  handle_ = handle;
  open_ = true;
  Load(std::move(controller));
}

void AnimControllerEditor::RequestClose() {
  if (draft_.history().IsDirty()) {
    pending_open_ = {};
    confirm_close_ = true;
    return;
  }
  CloseNow();
}

void AnimControllerEditor::CloseNow() {
  open_ = false;
  focused_ = false;
  confirm_close_ = false;
  handle_ = {};
  published_.reset();
  users_.clear();
  watched_ = {};
  player_ = nullptr;
  chosen_model_ = {};
}

void AnimControllerEditor::Load(
    std::shared_ptr<const AnimationController> controller) {
  draft_.Open(*controller);
  published_ = std::move(controller);
  constraint_ = -1;
  SelectLayer(0);
}

void AnimControllerEditor::FollowAsset() {
  auto current = Engine::asset_manager().Get<AnimationController>(handle_);
  if (current == published_) {
    return;
  }
  if (current && !draft_.history().IsDirty()) {
    Load(std::move(current));
    return;
  }
  // Unloaded together with one of its clips, or loaded over unsaved changes.
  Store(std::make_shared<AnimationController>(draft_.data()));
}

void AnimControllerEditor::Store(
    std::shared_ptr<AnimationController> controller) {
  AssetManager& assets = Engine::asset_manager();
  assets.RemoveDependencies(handle_);
  for (AssetHandle clip : ClipsOf(*controller)) {
    assets.AddDependency(handle_, clip);
  }
  assets.Store(handle_, controller);
  assets.SetLoadState(handle_, AssetLoadState::Unloaded,
                      AssetLoadState::Loaded);
  published_ = std::move(controller);
}

void AnimControllerEditor::Save() {
  Store(std::make_shared<AnimationController>(draft_.data()));
  if (!AssetRegistry::Save(handle_)) {
    LOG_ERROR("Could not save animation controller {}", handle_.ToString());
    return;
  }
  draft_.MarkSaved();
}

void AnimControllerEditor::Apply(AssetWindowAction action) {
  switch (action) {
    case AssetWindowAction::None:
      return;
    case AssetWindowAction::Save:
      Save();
      return;
    case AssetWindowAction::Undo:
      draft_.Undo();
      break;
    case AssetWindowAction::Redo:
      draft_.Redo();
      break;
    case AssetWindowAction::Revert:
      draft_.Revert();
      break;
  }
  graph_editor_.ReloadPositions();
  if (layer_ >= draft_.data().layers.size()) {
    SelectLayer(0);
  }
}

// --- Window ---

void AnimControllerEditor::Render() {
  if (!open_) {
    return;
  }
  if (!Engine::asset_manager().HasAsset(handle_)) {
    CloseNow();
    return;
  }
  FollowAsset();
  FindPreview();

  ImGui::SetNextWindowSize(ImVec2(1280, 760), ImGuiCond_FirstUseEver);
  // The question about unsaved changes is inside this window.
  if (confirm_close_) {
    ImGui::SetNextWindowCollapsed(false);
    ImGui::SetNextWindowFocus();
  }
  bool keep_open = true;
  if (!ImGui::Begin(kWindow, &keep_open)) {
    focused_ = false;
    ImGui::End();
    if (!keep_open) {
      RequestClose();
    }
    return;
  }
  focused_ = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);

  Apply(AssetWindowToolbar(ICON_LC_GIT_BRANCH, handle_, draft_.history()));
  if (focused_) {
    Apply(AssetWindowShortcut());
  }
  ui::layout::Separator();

  bool changed = false;
  if (ImGui::BeginTable(
          "##layout", 3,
          ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV)) {
    ImGui::TableSetupColumn("##lists", ImGuiTableColumnFlags_WidthStretch,
                            0.23f);
    ImGui::TableSetupColumn("##graph", ImGuiTableColumnFlags_WidthStretch,
                            0.47f);
    ImGui::TableSetupColumn("##properties", ImGuiTableColumnFlags_WidthStretch,
                            0.3f);
    ImGui::TableNextRow();
    // First, before a click can select something else: a text field that is
    // left by the same click still belongs to what was selected.
    ImGui::TableSetColumnIndex(2);
    if (ImGui::BeginChild("##properties", ImVec2(0.0f, 0.0f),
                          ImGuiChildFlags_AlwaysUseWindowPadding)) {
      changed |= RenderProperties();
    }
    ImGui::EndChild();
    ImGui::TableSetColumnIndex(0);
    if (ImGui::BeginChild("##lists", ImVec2(0.0f, 0.0f),
                          ImGuiChildFlags_AlwaysUseWindowPadding)) {
      changed |= RenderLayers();
      changed |= RenderConstraints();
      changed |= RenderParameters();
    }
    ImGui::EndChild();
    ImGui::TableSetColumnIndex(1);
    RenderPreviewBar();
    RenderGraph();
    ImGui::EndTable();
  }
  if (changed) {
    draft_.Touch();
  }
  // Nodes are dragged without an active item.
  if (!ImGui::IsAnyItemActive() && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
    draft_.Commit();
  }
  if (auto copy = draft_.Publish()) {
    Store(std::move(copy));
  }

  if (!keep_open) {
    RequestClose();
  }
  RenderConfirmClose();
  ImGui::End();
}

void AnimControllerEditor::RenderConfirmClose() {
  UnsavedAnswer answer =
      UnsavedChangesPopup(std::exchange(confirm_close_, false), handle_);
  if (answer == UnsavedAnswer::None) {
    return;
  }
  AssetHandle next = std::exchange(pending_open_, {});
  if (answer == UnsavedAnswer::Cancel) {
    return;
  }
  if (answer == UnsavedAnswer::Save) {
    Save();
    if (draft_.history().IsDirty()) {
      return;
    }
  } else {
    draft_.Revert();
    Store(std::make_shared<AnimationController>(draft_.data()));
  }
  CloseNow();
  if (next.IsValid()) {
    Open(next);
  }
}

// --- Lists ---

void AnimControllerEditor::SelectLayer(size_t index) {
  layer_ = index;
  graph_delegate_.Reset();
  graph_editor_.Reset();
}

bool AnimControllerEditor::RenderLayers() {
  AnimationController& controller = draft_.data();
  bool changed = false;
  ui::section::BeginSection("Layers", ICON_LC_LAYERS);
  // The one that is laid over the others is on top.
  const int last = static_cast<int>(controller.layers.size()) - 1;
  std::vector<ui::list::Row> rows;
  for (int i = last; i >= 0; i--) {
    const AnimationLayer& layer = controller.layers[i];
    ui::list::Row row;
    row.label = layer.name;
    row.icon =
        layer.mode == LayerMode::Additive ? ICON_LC_PLUS : ICON_LC_LAYERS_2;
    row.note = player_ ? player_->CurrentState(i) : "";
    row.playing = player_ != nullptr;
    rows.push_back(std::move(row));
  }
  const ui::list::Action action =
      ui::list::Sortable("Layers", rows, last - static_cast<int>(layer_));
  if (action.clicked >= 0) {
    SelectLayer(last - action.clicked);
    constraint_ = -1;
  }
  if (action.from >= 0) {
    MoveEntry(controller.layers, last - action.from, last - action.to);
    SelectLayer(last - action.to);
    changed = true;
  }
  if (action.removed >= 0) {
    controller.layers.erase(controller.layers.begin() + last - action.removed);
    SelectLayer(0);
    changed = true;
  }
  ImGui::Spacing();
  if (ImGui::Button(ICON_LC_PLUS " Add Layer")) {
    SelectLayer(AddLayer(controller));
    constraint_ = -1;
    changed = true;
  }
  FieldHint("Goes on top of the others. Drag to change the order.");
  EndPaddedSection();
  return changed;
}

bool AnimControllerEditor::RenderParameters() {
  AnimationController& controller = draft_.data();
  const float size = ImGui::GetFrameHeight();
  bool changed = false;
  std::string removed;
  std::pair<std::string, std::string> renamed;
  ui::section::BeginSection("Parameters", ICON_LC_SLIDERS_HORIZONTAL);
  if (!controller.parameters.empty() &&
      ImGui::BeginTable("##parameters", 5, ImGuiTableFlags_SizingFixedFit)) {
    ImGui::TableSetupColumn("");
    ImGui::TableSetupColumn("Name", ImGuiTableColumnFlags_WidthStretch, 0.45f);
    ImGui::TableSetupColumn("Default", ImGuiTableColumnFlags_WidthStretch,
                            0.3f);
    ImGui::TableSetupColumn("Fade", ImGuiTableColumnFlags_WidthStretch, 0.25f);
    ImGui::TableSetupColumn("");
    ImGui::TableNextRow();
    for (int i = 0; i < ImGui::TableGetColumnCount(); i++) {
      ImGui::TableNextColumn();
      ImGui::TextDisabled("%s", ImGui::TableGetColumnName(i));
    }
    for (auto& [name, parameter] : controller.parameters) {
      ImGui::PushID(name.c_str());
      ImGui::TableNextRow();
      ImGui::TableNextColumn();
      ImGui::AlignTextToFramePadding();
      ImGui::TextDisabled("%s", ParameterTypeIcon(parameter.type));
      FieldHint(ParameterTypeName(parameter.type));
      ImGui::TableNextColumn();
      ImGui::SetNextItemWidth(-1);
      auto new_name =
          NameInput("##name", name, [&controller](const std::string& taken) {
            return controller.parameters.contains(taken);
          });
      if (new_name) {
        renamed = {name, *new_name};
      }
      ImGui::TableNextColumn();
      ImGui::SetNextItemWidth(-1);
      changed |= ParameterValue(parameter);
      FieldHint("What it starts with");
      ImGui::TableNextColumn();
      if (parameter.type != AnimParamType::Trigger) {
        ImGui::SetNextItemWidth(-1);
        changed |=
            ImGui::DragFloat("##fade", &parameter.fade, 0.01f, 0.0f, 10.0f,
                             "%.2f s", ImGuiSliderFlags_AlwaysClamp);
        FieldHint(
            "Seconds in which weights and blends follow a new value. "
            "Conditions see it at once.");
      }
      ImGui::TableNextColumn();
      if (ImGui::Button(ICON_LC_X, ImVec2(size, size))) {
        removed = name;
      }
      ImGui::PopID();
    }
    ImGui::EndTable();
  }
  if (!removed.empty()) {
    controller.parameters.erase(removed);
    changed = true;
  }
  if (!renamed.second.empty()) {
    changed |= RenameParameter(controller, renamed.first, renamed.second);
  }

  if (ImGui::Button(ICON_LC_PLUS " Add Parameter")) {
    ImGui::OpenPopup("##parameter types");
  }
  if (ImGui::BeginPopup("##parameter types")) {
    for (AnimParamType type : {AnimParamType::Bool, AnimParamType::Int,
                               AnimParamType::Float, AnimParamType::Trigger}) {
      if (ImGui::MenuItem(std::format("{}  {}", ParameterTypeIcon(type),
                                      ParameterTypeName(type))
                              .c_str())) {
        AddParameter(controller, type);
        changed = true;
      }
    }
    ImGui::EndPopup();
  }
  EndPaddedSection();
  return changed;
}

bool AnimControllerEditor::RenderConstraints() {
  AnimationController& controller = draft_.data();
  bool changed = false;
  ui::section::BeginSection("Constraints", ICON_LC_BONE);
  std::vector<ui::list::Row> rows;
  for (const RigConstraint& constraint : controller.constraints) {
    rows.push_back({.label = constraint.name,
                    .icon = ConstraintIcon(constraint),
                    .note = ConstraintTypeName(constraint)});
  }
  const bool shown = graph_delegate_.selected_state() < 0 &&
                     graph_delegate_.selected_transition() < 0;
  const ui::list::Action action =
      ui::list::Sortable("Constraints", rows, shown ? constraint_ : -1);
  if (action.clicked >= 0) {
    constraint_ = action.clicked;
    graph_editor_.ClearSelection();
  }
  if (action.from >= 0) {
    MoveEntry(controller.constraints, action.from, action.to);
    constraint_ = action.to;
    changed = true;
  }
  if (action.removed >= 0) {
    controller.constraints.erase(controller.constraints.begin() +
                                 action.removed);
    constraint_ = -1;
    changed = true;
  }
  ImGui::Spacing();
  if (ImGui::Button(ICON_LC_PLUS " Add Constraint")) {
    ImGui::OpenPopup("##constraint types");
  }
  FieldHint(
      "Changes the finished pose, one after the other from the top. Drag to "
      "change the order.");
  if (ImGui::BeginPopup("##constraint types")) {
    std::optional<decltype(RigConstraint::settings)> added;
    if (ImGui::MenuItem(ICON_LC_ROTATE_3D "  Turn")) {
      added = TurnConstraint();
    }
    FieldHint("Turns bones by a parameter, such as where a character aims.");
    if (ImGui::MenuItem(ICON_LC_HAND "  Reach")) {
      added = ReachConstraint();
    }
    FieldHint("Bends an arm or a leg so that its hand or foot is at a target.");
    if (ImGui::MenuItem(ICON_LC_FOOTPRINTS "  Feet")) {
      added = FeetConstraint();
    }
    FieldHint("Keeps feet above the ground and changes the length of steps.");
    if (ImGui::MenuItem(ICON_LC_WIND "  Cloth")) {
      added = ClothConstraint();
    }
    FieldHint("Lets a skirt, a cape or hair swing and keeps it off the body.");
    if (added) {
      AddConstraint(controller, std::move(*added));
      constraint_ = static_cast<int>(controller.constraints.size()) - 1;
      graph_editor_.ClearSelection();
      changed = true;
    }
    ImGui::EndPopup();
  }
  EndPaddedSection();
  return changed;
}

// --- Properties ---

bool AnimControllerEditor::RenderProperties() {
  AnimationController& controller = draft_.data();
  AnimPropertiesContext context = {
      .controller = controller, .rig = rig_, .player = player_};
  bool changed = false;
  AnimationLayer* layer =
      layer_ < controller.layers.size() ? &controller.layers[layer_] : nullptr;
  const int state_id = graph_delegate_.selected_state();
  AnimationState* state = layer ? FindState(*layer, state_id) : nullptr;
  AnimationTransition* transition =
      layer ? FindTransition(*layer, graph_delegate_.selected_transition())
            : nullptr;
  if (state) {
    if (blend_state_ != state_id) {
      blend_state_ = state_id;
      blend_ = {};
    }
    changed = StateProperties(context, *layer, *state, blend_);
  } else if (transition) {
    changed = TransitionProperties(context, *layer, *transition);
  } else if (constraint_ >= 0 &&
             constraint_ < static_cast<int>(controller.constraints.size())) {
    changed =
        ConstraintProperties(context, controller.constraints[constraint_]);
  } else if (layer) {
    changed = LayerProperties(context, layer_);
  } else {
    ImGui::TextDisabled("Add a layer to begin.");
  }
  if (context.show_transition >= 0) {
    graph_editor_.SelectLink(context.show_transition);
  }
  return changed;
}

// --- Graph and preview ---

void AnimControllerEditor::FindPreview() {
  users_.clear();
  player_ = nullptr;
  preview_model_ = chosen_model_;
  for (const auto& scene : Engine::scene_manager().GetLoadedScenes()) {
    for (auto [entity, animator] :
         scene->GetRegistry().view<AnimatorComponent>().each()) {
      if (animator.controller_handle == handle_) {
        users_.emplace_back(entity, scene->GetHandle());
      }
    }
  }
  if (!std::ranges::contains(users_, watched_)) {
    watched_ = users_.empty() ? EntityRef() : users_.front();
  }
  if (Entity entity = watched_.Resolve()) {
    const auto& animator = entity.GetComponent<AnimatorComponent>();
    player_ = animator.player.controller() ? &animator.player : nullptr;
    if (!preview_model_.IsValid()) {
      preview_model_ =
          SkinnedModelOf(entity.GetScene()->GetRegistry(), entity.handle());
    }
  }

  std::shared_ptr<const Model> model =
      Engine::asset_manager().GetOrStartLoad<Model>(preview_model_);
  if (model != rig_model_.lock() || (!model && !rig_.nodes.empty())) {
    rig_model_ = model;
    rig_ = model ? RigNodes::From(*model) : RigNodes();
  }
}

void AnimControllerEditor::RenderPreviewBar() {
  const float width = ImGui::GetFontSize() * 13.0f;
  ImGui::AlignTextToFramePadding();
  ImGui::TextDisabled(ICON_LC_BONE);
  ImGui::SameLine();
  ImGui::SetNextItemWidth(width);
  AssetHandle model = preview_model_;
  if (AssetCombo("##model", AssetType::Model, model, true,
                 "(No preview model)")) {
    chosen_model_ = model;
  }
  FieldHint(
      "The model whose bones the fields offer. The controller itself works "
      "with any model.");
  ImGui::SameLine();
  ImGui::TextDisabled(ICON_LC_EYE);
  ImGui::SameLine();
  if (users_.empty()) {
    ImGui::TextDisabled("Nothing in the scene uses this controller");
    return;
  }
  auto name_of = [](const EntityRef& user) {
    return user.Resolve().GetName();
  };
  ImGui::SetNextItemWidth(width);
  if (ImGui::BeginCombo("##watched", name_of(watched_).c_str())) {
    for (size_t i = 0; i < users_.size(); i++) {
      ImGui::PushID(static_cast<int>(i));
      if (ImGui::Selectable(name_of(users_[i]).c_str(),
                            users_[i] == watched_)) {
        watched_ = users_[i];
      }
      ImGui::PopID();
    }
    ImGui::EndCombo();
  }
  FieldHint("The entity whose states are shown while the game plays.");
}

void AnimControllerEditor::RenderGraph() {
  std::vector<AnimationLayer>& layers = draft_.data().layers;
  if (layer_ >= layers.size()) {
    return;
  }
  if (ImGui::BeginChild("##graph")) {
    graph_delegate_.Bind(layers[layer_], layer_, player_);
    graph_editor_.Render(graph_delegate_);
    // A click beside the nodes goes back to the layer.
    if (ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) &&
        ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
      constraint_ = -1;
    }
    switch (graph_delegate_.TakeChange()) {
      case AnimGraphDelegate::Change::None:
        break;
      case AnimGraphDelegate::Change::Layout:
        draft_.TouchLayout();
        break;
      case AnimGraphDelegate::Change::Data:
        draft_.Touch();
        break;
    }
  }
  ImGui::EndChild();
}

}  // namespace wiesel::editor
