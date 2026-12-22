//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "w_particle_editor.h"

#include <imgui.h>
#include <glm/gtc/quaternion.hpp>
#include <nlohmann/json.hpp>

#include "asset/w_asset_manager.h"
#include "asset/w_asset_registry.h"
#include "math/w_math.h"
#include "particles/w_particle_component.h"
#include "particles/w_particle_emitter.h"
#include "particles/w_particle_serializer.h"
#include "physics/w_collider.h"
#include "rendering/w_renderer.h"
#include "scene/w_entity.h"
#include "scene/w_scene_manager.h"
#include "systems/w_particle_system.h"
#include "ui/w_ui_field.h"
#include "ui/w_ui_layout.h"
#include "util/imgui/imgui_lucide.h"
#include "util/w_logger.h"
#include "util/w_vfs.h"
#include "w_editor_asset_ui.h"
#include "w_editor_components.h"
#include "w_engine.h"
#include "w_particle_widgets.h"

// TOCHECK: this panel and the widgets in w_particle_widgets.cc compile but
// have never been opened. Layout, mouse handling in the curve and gradient
// editors, and the preview viewport all need a pass in the running editor.

namespace wiesel::editor {

namespace {

using ui::field::PrefixLabel;

constexpr size_t kMaxUndoSteps = 128;
constexpr float kMinPreviewSize = 16.0f;
constexpr float kRestartDelay = 0.5f;
constexpr float kOrbitSensitivity = 0.4f;
constexpr float kMinOrbitDistance = 0.5f;
constexpr float kMaxOrbitDistance = 200.0f;
constexpr const char* kConfirmPopup = "Unsaved Particle Effect";

bool FloatField(const char* label, float& value, float speed = 0.01f,
                float min = 0.0f, float max = 0.0f,
                const char* format = "%.3f") {
  return ImGui::DragFloat(PrefixLabel(label).c_str(), &value, speed, min, max,
                          format);
}

bool SliderField(const char* label, float& value, float min, float max) {
  return ImGui::SliderFloat(PrefixLabel(label).c_str(), &value, min, max);
}

bool IntField(const char* label, int32_t& value, int32_t min, int32_t max) {
  int v = value;
  if (ImGui::DragInt(PrefixLabel(label).c_str(), &v, 0.25f, min, max, "%d",
                     ImGuiSliderFlags_AlwaysClamp)) {
    value = v;
    return true;
  }
  return false;
}

bool CountField(const char* label, uint32_t& value, uint32_t min,
                uint32_t max) {
  int v = static_cast<int>(value);
  if (ImGui::DragInt(PrefixLabel(label).c_str(), &v, 1.0f,
                     static_cast<int>(min), static_cast<int>(max), "%d",
                     ImGuiSliderFlags_AlwaysClamp)) {
    value = static_cast<uint32_t>(std::max(v, 0));
    return true;
  }
  return false;
}

bool BoolField(const char* label, bool& value) {
  return ImGui::Checkbox(PrefixLabel(label).c_str(), &value);
}

bool Vec3Field(const char* label, glm::vec3& value, float speed = 0.01f) {
  return ImGui::DragFloat3(PrefixLabel(label).c_str(), &value.x, speed);
}

// `items` is a zero-separated list, as ImGui::Combo takes it.
template <typename Enum>
bool EnumField(const char* label, Enum& value, const char* items) {
  int index = static_cast<int>(value);
  if (ImGui::Combo(PrefixLabel(label).c_str(), &index, items)) {
    value = static_cast<Enum>(index);
    return true;
  }
  return false;
}

void Hint(const char* text) {
  ImGui::PushTextWrapPos(0.0f);
  ImGui::TextDisabled("%s", text);
  ImGui::PopTextWrapPos();
}

// Header of one module. `enabled` is null for modules that are always on.
// Returns whether the body should be drawn.
bool ModuleHeader(const char* label, bool* enabled, bool& changed,
                  bool default_open = false) {
  ImGui::PushID(label);
  if (enabled) {
    changed |= ImGui::Checkbox("##enabled", enabled);
    ImGui::SameLine();
  }
  bool open = ImGui::CollapsingHeader(
      label, default_open ? ImGuiTreeNodeFlags_DefaultOpen : 0);
  ImGui::PopID();
  return open;
}

// Scopes a module's body: its own ID space, and greyed out while disabled.
class ModuleBody {
 public:
  ModuleBody(const char* id, bool enabled) : enabled_(enabled) {
    ImGui::PushID(id);
    ImGui::Indent(4.0f);
    if (!enabled_) {
      ImGui::BeginDisabled();
    }
  }

  ~ModuleBody() {
    if (!enabled_) {
      ImGui::EndDisabled();
    }
    ImGui::Unindent(4.0f);
    ImGui::Spacing();
    ImGui::PopID();
  }

 private:
  bool enabled_;
};

}  // namespace

ParticleEditor::ParticleEditor() = default;
ParticleEditor::~ParticleEditor() = default;

void ParticleEditor::Open(AssetHandle handle) {
  if (open_ && handle == handle_) {
    ImGui::SetWindowFocus(ICON_LC_SPARKLES
                          "  Particle Effect###ParticleEditor");
    return;
  }
  if (open_ && dirty_) {
    pending_open_ = handle;
    confirm_close_ = true;
    return;
  }
  auto data = Engine::asset_manager().LoadAndGet<ParticleEffectData>(handle);
  if (!data) {
    LOG_ERROR("Could not open particle effect {}", handle.ToString());
    return;
  }
  CloseNow();
  handle_ = handle;
  effect_ = std::move(data);
  open_ = true;
  stopped_by_user_ = false;
  ResetHistory();
  saved_ = committed_;
  dirty_ = false;
}

void ParticleEditor::RequestClose() {
  if (!open_) {
    return;
  }
  if (dirty_) {
    pending_open_ = {};
    confirm_close_ = true;
    return;
  }
  CloseNow();
}

void ParticleEditor::Shutdown() {
  CloseNow();
}

void ParticleEditor::CloseNow() {
  open_ = false;
  focused_ = false;
  dirty_ = false;
  confirm_close_ = false;
  effect_.reset();
  handle_ = {};
  committed_.clear();
  saved_.clear();
  undo_stack_.clear();
  redo_stack_.clear();
  edit_pending_ = false;
  DestroyPreview();
}

void ParticleEditor::Save() {
  if (!effect_) {
    return;
  }
  CommitEdit();
  if (!AssetRegistry::Save(handle_)) {
    LOG_ERROR("Could not save particle effect {}", handle_.ToString());
    return;
  }
  saved_ = committed_;
  dirty_ = false;
}

void ParticleEditor::Revert(bool undoable) {
  const AssetMetadata* meta = Engine::asset_manager().GetMetadata(handle_);
  if (!meta || !effect_) {
    return;
  }
  VfsFile file = Engine::vfs()->Open(meta->virtual_source_path);
  if (!file) {
    LOG_ERROR("Could not read {}", meta->virtual_source_path);
    return;
  }
  std::string content((std::istreambuf_iterator<char>(file.Stream())),
                      std::istreambuf_iterator<char>());
  nlohmann::json j = nlohmann::json::parse(content, nullptr, false);
  if (j.is_discarded()) {
    LOG_ERROR("{} is not valid JSON", meta->virtual_source_path);
    return;
  }
  DeserializeParticleEffect(j, *effect_);
  if (undoable) {
    edit_pending_ = true;
    CommitEdit();
  } else {
    ResetHistory();
  }
  saved_ = committed_;
  dirty_ = false;
}

std::string ParticleEditor::Snapshot() const {
  return SerializeParticleEffect(*effect_).dump();
}

void ParticleEditor::ApplySnapshot(const std::string& snapshot) {
  nlohmann::json j = nlohmann::json::parse(snapshot, nullptr, false);
  if (!j.is_discarded()) {
    DeserializeParticleEffect(j, *effect_);
  }
}

void ParticleEditor::ResetHistory() {
  committed_ = Snapshot();
  undo_stack_.clear();
  redo_stack_.clear();
  edit_pending_ = false;
}

void ParticleEditor::CommitEdit() {
  if (!edit_pending_ || !effect_) {
    return;
  }
  edit_pending_ = false;
  std::string now = Snapshot();
  if (now != committed_) {
    undo_stack_.push_back(std::move(committed_));
    if (undo_stack_.size() > kMaxUndoSteps) {
      undo_stack_.erase(undo_stack_.begin());
    }
    redo_stack_.clear();
    committed_ = std::move(now);
  }
  dirty_ = committed_ != saved_;
}

void ParticleEditor::Undo() {
  CommitEdit();
  if (undo_stack_.empty()) {
    return;
  }
  redo_stack_.push_back(std::move(committed_));
  committed_ = std::move(undo_stack_.back());
  undo_stack_.pop_back();
  ApplySnapshot(committed_);
  dirty_ = committed_ != saved_;
}

void ParticleEditor::Redo() {
  CommitEdit();
  if (redo_stack_.empty()) {
    return;
  }
  undo_stack_.push_back(std::move(committed_));
  committed_ = std::move(redo_stack_.back());
  redo_stack_.pop_back();
  ApplySnapshot(committed_);
  dirty_ = committed_ != saved_;
}

void ParticleEditor::EnsurePreview() {
  if (!preview_scenes_.empty()) {
    return;
  }
  preview_scenes_.push_back(std::make_unique<Scene>());
  preview_multi_ = std::make_unique<MultiScene>(preview_scenes_);

  Scene& scene = *preview_scenes_.front();
  Entity entity = scene.CreateEntity("Particle Preview");
  auto& component = entity.AddComponent<ParticleEmitterComponent>();
  component.effect = handle_;
  component.play_on_start = true;
  preview_entity_ = entity.handle();

  camera_.viewport_size = {512.0f, 512.0f};
  camera_.aspect_ratio = 1.0f;
  camera_.field_of_view = 60.0f;
  camera_.near_plane = 0.05f;
  camera_.far_plane = 500.0f;
  camera_.view_changed = true;
  camera_.resource_pipeline_version = 0;
  camera_transform_.SetScale(glm::vec3(1.0f));
  Engine::renderer()->SetupCameraComponent(camera_);
}

void ParticleEditor::DestroyPreview() {
  render_graph_ = nullptr;
  camera_.render_graph = nullptr;
  camera_.resource_pool.Clear();
  camera_.resource_pipeline_version = 0;
  preview_multi_.reset();
  preview_scenes_.clear();
  preview_entity_ = entt::null;
  preview_visible_ = false;
  move_angle_ = 0.0f;
  finished_time_ = 0.0f;
}

void ParticleEditor::RestartPreview() {
  ParticleEmitter* emitter = PreviewEmitter();
  if (!emitter) {
    return;
  }
  emitter->Restart();
  // The dropped count shown in the toolbar is per run.
  preview_scenes_.front()->GetSystem<ParticleSystem>()->ResetDropStats();
}

uint64_t ParticleEditor::PreviewDroppedParticles() {
  if (preview_scenes_.empty()) {
    return 0;
  }
  auto* system = preview_scenes_.front()->GetSystem<ParticleSystem>();
  return system ? system->GetDropStats().particles : 0;
}

ParticleEmitter* ParticleEditor::PreviewEmitter() {
  if (preview_scenes_.empty()) {
    return nullptr;
  }
  Scene& scene = *preview_scenes_.front();
  auto* system = scene.GetSystem<ParticleSystem>();
  return system ? system->GetEmitter(scene, preview_entity_) : nullptr;
}

void ParticleEditor::Update(float delta_time) {
  if (!open_) {
    return;
  }
  // The asset can be reloaded or deleted behind the panel's back.
  AssetManager& assets = Engine::asset_manager();
  if (!assets.HasAsset(handle_)) {
    CloseNow();
    return;
  }
  auto current = assets.Get<ParticleEffectData>(handle_);
  if (current && current != effect_) {
    effect_ = std::move(current);
    ResetHistory();
    saved_ = committed_;
    dirty_ = false;
  }

  EnsurePreview();
  Scene& scene = *preview_scenes_.front();
  float step = delta_time * preview_speed_;

  auto& transform = scene.GetComponent<TransformComponent>(preview_entity_);
  if (move_emitter_) {
    move_angle_ += move_speed_ / std::max(move_radius_, 0.01f) * step;
    transform.SetPosition(glm::vec3(std::cos(move_angle_) * move_radius_, 0.0f,
                                    std::sin(move_angle_) * move_radius_));
  } else {
    transform.SetPosition(glm::vec3(0.0f));
  }
  // Runs the transform system, so the emitter sees its new matrix.
  scene.OnUpdateEditor(delta_time);

  auto* system = scene.GetSystem<ParticleSystem>();
  if (!system) {
    return;
  }
  entt::entity entities[] = {preview_entity_};
  system->UpdatePreview(scene, entities, step);

  ParticleEmitter* emitter = system->GetEmitter(scene, preview_entity_);
  if (auto_restart_ && !stopped_by_user_ && emitter && emitter->IsFinished()) {
    finished_time_ += delta_time;
    if (finished_time_ > kRestartDelay) {
      RestartPreview();
      finished_time_ = 0.0f;
    }
  } else {
    finished_time_ = 0.0f;
  }
}

void ParticleEditor::RenderPreview() {
  if (!open_ || !preview_visible_ || preview_scenes_.empty()) {
    return;
  }
  Scene& scene = *preview_scenes_.front();
  // The IBL feature caches its maps by skybox texture. Lending the preview
  // the open scene's skybox keeps that cache from flipping between views.
  if (Scene* active = Engine::scene_manager().GetActiveScene()) {
    scene.SetSkybox(active->GetSkybox());
  }
  // TOCHECK: this runs the shared default pipeline over a second set of
  // scenes in the same frame as the main views. That was checked by reading
  // the features, not on a GPU with ray-traced shadows enabled: there the
  // TLAS is rebuilt per view, and an empty preview scene makes the next main
  // view build it from scratch.
  SceneManager::ExternalViewOptions options;
  options.show_grid = show_grid_;
  // The preview's own emitter would get an icon drawn over the effect.
  options.show_icons = false;
  Engine::scene_manager().RenderExternalView(*preview_multi_, scene, camera_,
                                             camera_transform_, options,
                                             render_graph_);
}

void ParticleEditor::Render() {
  if (!open_ || !effect_) {
    return;
  }

  ImGui::SetNextWindowSize(ImVec2(1180, 760), ImGuiCond_FirstUseEver);
  // The unsaved-changes dialog lives inside this window, so the window has
  // to be showing for it to appear.
  if (confirm_close_) {
    ImGui::SetNextWindowCollapsed(false);
    ImGui::SetNextWindowFocus();
  }
  bool keep_open = true;
  bool visible = ImGui::Begin(
      ICON_LC_SPARKLES "  Particle Effect###ParticleEditor", &keep_open);
  if (!visible) {
    preview_visible_ = false;
    focused_ = false;
    ImGui::End();
    if (!keep_open) {
      RequestClose();
    }
    return;
  }
  focused_ = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);

  RenderToolbar();
  ui::layout::Separator();

  bool changed = false;
  preview_visible_ = false;
  if (ImGui::BeginTable(
          "##layout", 2,
          ImGuiTableFlags_Resizable | ImGuiTableFlags_BordersInnerV)) {
    ImGui::TableSetupColumn("##modules", ImGuiTableColumnFlags_WidthStretch,
                            0.42f);
    ImGui::TableSetupColumn("##preview", ImGuiTableColumnFlags_WidthStretch,
                            0.58f);
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    if (ImGui::BeginChild("##modules")) {
      changed = RenderModules();
    }
    ImGui::EndChild();
    ImGui::TableSetColumnIndex(1);
    if (ImGui::BeginChild("##preview")) {
      RenderPreviewPane();
    }
    ImGui::EndChild();
    ImGui::EndTable();
  }

  if (focused_ && !ImGui::GetIO().WantTextInput) {
    if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_Z) ||
        ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Y)) {
      Redo();
    } else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_Z)) {
      Undo();
    } else if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_S)) {
      Save();
    }
  }

  RenderConfirmClose();
  ImGui::End();

  // The confirm dialog may have closed the panel.
  if (!open_ || !effect_) {
    return;
  }
  if (changed) {
    dirty_ = true;
    edit_pending_ = true;
  }
  if (edit_pending_ && !ImGui::IsAnyItemActive()) {
    CommitEdit();
  }
  if (!keep_open) {
    RequestClose();
  }
}

void ParticleEditor::RenderToolbar() {
  const AssetMetadata* meta = Engine::asset_manager().GetMetadata(handle_);
  ImGui::AlignTextToFramePadding();
  ImGui::TextDisabled(ICON_LC_SPARKLES);
  ImGui::SameLine();
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted(meta ? meta->name.c_str() : "Particle Effect");
  if (dirty_) {
    ImGui::SameLine();
    ImGui::TextDisabled("*");
  }

  const ImGuiStyle& style = ImGui::GetStyle();
  const char* labels[] = {ICON_LC_UNDO_2 "##undo", ICON_LC_REDO_2 "##redo",
                          "Revert", "Save"};
  float tools_width = 0.0f;
  for (const char* label : labels) {
    tools_width += ImGui::CalcTextSize(label, nullptr, true).x +
                   style.FramePadding.x * 2.0f + style.ItemSpacing.x;
  }
  float avail = ImGui::GetContentRegionAvail().x;
  if (avail > tools_width) {
    ImGui::SameLine();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + avail - tools_width);
  }

  bool can_undo = !undo_stack_.empty() || edit_pending_;
  ImGui::BeginDisabled(!can_undo);
  if (ImGui::Button(labels[0])) {
    Undo();
  }
  ImGui::EndDisabled();
  if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
    ImGui::SetTooltip("Undo (Ctrl+Z)");
  }
  ImGui::SameLine();
  ImGui::BeginDisabled(redo_stack_.empty());
  if (ImGui::Button(labels[1])) {
    Redo();
  }
  ImGui::EndDisabled();
  if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
    ImGui::SetTooltip("Redo (Ctrl+Y)");
  }
  ImGui::SameLine();
  ImGui::BeginDisabled(!dirty_);
  if (ImGui::Button(labels[2])) {
    Revert(true);
  }
  ImGui::EndDisabled();
  if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
    ImGui::SetTooltip("Back to the saved file");
  }
  ImGui::SameLine();
  if (ImGui::Button(labels[3])) {
    Save();
  }
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip("Save (Ctrl+S)");
  }
}

void ParticleEditor::RenderConfirmClose() {
  if (confirm_close_) {
    confirm_close_ = false;
    ImGui::OpenPopup(kConfirmPopup);
  }
  if (!ImGui::BeginPopupModal(kConfirmPopup, nullptr,
                              ImGuiWindowFlags_AlwaysAutoResize)) {
    return;
  }
  const AssetMetadata* meta = Engine::asset_manager().GetMetadata(handle_);
  ImGui::Text("'%s' has unsaved changes.", meta ? meta->name.c_str() : "");
  ImGui::Spacing();

  bool finish = false;
  if (ImGui::Button("Save")) {
    Save();
    finish = !dirty_;
  }
  ImGui::SameLine();
  if (ImGui::Button("Discard")) {
    // The edits live in the loaded asset, so dropping them means reloading.
    Revert(false);
    finish = true;
  }
  ImGui::SameLine();
  if (ImGui::Button("Cancel")) {
    pending_open_ = {};
    ImGui::CloseCurrentPopup();
  }
  if (finish) {
    ImGui::CloseCurrentPopup();
  }
  ImGui::EndPopup();

  if (finish) {
    AssetHandle next = pending_open_;
    pending_open_ = {};
    CloseNow();
    if (next.IsValid()) {
      Open(next);
    }
  }
}

void ParticleEditor::RenderPreviewPane() {
  ParticleEmitter* emitter = PreviewEmitter();
  const ImGuiStyle& style = ImGui::GetStyle();

  bool playing = emitter && !emitter->IsPaused() &&
                 (emitter->IsEmitting() || emitter->IsAlive());
  if (ImGui::Button(playing ? ICON_LC_PAUSE "##toggle"
                            : ICON_LC_PLAY "##toggle")) {
    if (emitter) {
      if (playing) {
        emitter->Pause();
      } else {
        emitter->Play();
        stopped_by_user_ = false;
      }
    }
  }
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip(playing ? "Pause" : "Play");
  }
  ImGui::SameLine();
  if (ImGui::Button(ICON_LC_ROTATE_CCW "##restart") && emitter) {
    RestartPreview();
    stopped_by_user_ = false;
  }
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip("Restart");
  }
  ImGui::SameLine();
  if (ImGui::Button(ICON_LC_SQUARE "##stop") && emitter) {
    emitter->Stop(true);
    stopped_by_user_ = true;
  }
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip("Stop and clear");
  }
  ImGui::SameLine();
  ImGui::SetNextItemWidth(110.0f);
  ImGui::SliderFloat("##speed", &preview_speed_, 0.0f, 3.0f, "%.2fx");
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip("Preview speed");
  }
  ImGui::SameLine();
  if (ImGui::Button("View")) {
    ImGui::OpenPopup("##view");
  }
  if (ImGui::BeginPopup("##view")) {
    ImGui::Checkbox("Grid", &show_grid_);
    ImGui::Checkbox("Replay when finished", &auto_restart_);
    ImGui::Checkbox("Move emitter", &move_emitter_);
    ImGui::BeginDisabled(!move_emitter_);
    ImGui::SetNextItemWidth(120.0f);
    ImGui::DragFloat("Radius", &move_radius_, 0.05f, 0.1f, 50.0f);
    ImGui::SetNextItemWidth(120.0f);
    ImGui::DragFloat("Speed", &move_speed_, 0.05f, 0.0f, 50.0f);
    ImGui::EndDisabled();
    if (ImGui::Button("Reset Camera")) {
      orbit_yaw_ = 30.0f;
      orbit_pitch_ = 20.0f;
      orbit_distance_ = 7.0f;
      orbit_target_ = {0.0f, 1.0f, 0.0f};
    }
    ImGui::EndPopup();
  }

  char stats[96];
  uint32_t particle_count = emitter ? emitter->GetParticleCount(true) : 0u;
  uint64_t dropped = PreviewDroppedParticles();
  if (dropped > 0) {
    // At its Max Particles: the effect asked for more than it may hold.
    std::snprintf(stats, sizeof(stats), "%u particles, %llu dropped",
                  particle_count, static_cast<unsigned long long>(dropped));
  } else {
    std::snprintf(stats, sizeof(stats), "%u particles", particle_count);
  }
  float stats_width = ImGui::CalcTextSize(stats).x;
  float remaining = ImGui::GetContentRegionAvail().x;
  ImGui::SameLine();
  if (remaining > stats_width + style.ItemSpacing.x) {
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() +
                         ImGui::GetContentRegionAvail().x - stats_width);
  }
  ImGui::AlignTextToFramePadding();
  ImGui::TextDisabled("%s", stats);

  ImVec2 avail = ImGui::GetContentRegionAvail();
  if (avail.x < kMinPreviewSize || avail.y < kMinPreviewSize) {
    return;
  }
  preview_visible_ = true;

  // The camera target follows the pane's size.
  glm::vec2 wanted{std::floor(avail.x), std::floor(avail.y)};
  if (wanted != camera_.viewport_size) {
    camera_.viewport_size = wanted;
    camera_.aspect_ratio = wanted.x / wanted.y;
    camera_.view_changed = true;
    camera_.resource_pipeline_version = 0;
  }

  ImVec2 image_min = ImGui::GetCursorScreenPos();
  ImVec2 image_max(image_min.x + avail.x, image_min.y + avail.y);
  ImGui::InvisibleButton("##viewport", avail,
                         ImGuiButtonFlags_MouseButtonLeft |
                             ImGuiButtonFlags_MouseButtonRight |
                             ImGuiButtonFlags_MouseButtonMiddle);
  bool hovered = ImGui::IsItemHovered();
  bool active = ImGui::IsItemActive();

  ImDrawList* draw_list = ImGui::GetWindowDrawList();
  std::shared_ptr<DescriptorSet> output =
      camera_.resource_pool.GetDescriptor("PipelineOutputDescriptor");
  if (output) {
    draw_list->AddImage(reinterpret_cast<ImTextureID>(output->descriptor_set_),
                        image_min, image_max);
  } else {
    draw_list->AddRectFilled(image_min, image_max,
                             ImGui::GetColorU32(ImGuiCol_FrameBg));
  }

  // Orbit with the left or right button, pan with the middle one, zoom with
  // the wheel. The camera's axes come from the angles directly: the
  // transform's own matrix is only refreshed when the view is rendered, a
  // frame later.
  ImGuiIO& io = ImGui::GetIO();
  if (active && !ImGui::IsMouseDown(ImGuiMouseButton_Middle)) {
    orbit_yaw_ += io.MouseDelta.x * kOrbitSensitivity;
    orbit_pitch_ = glm::clamp(
        orbit_pitch_ + io.MouseDelta.y * kOrbitSensitivity, -89.0f, 89.0f);
  }
  glm::vec3 rotation{orbit_pitch_, orbit_yaw_, 0.0f};
  glm::mat3 axes = glm::mat3_cast(math::EulerToQuat(rotation));
  if (active && ImGui::IsMouseDown(ImGuiMouseButton_Middle)) {
    float scale = orbit_distance_ * 0.0025f;
    orbit_target_ -= axes[0] * (io.MouseDelta.x * scale);
    orbit_target_ += axes[1] * (io.MouseDelta.y * scale);
  }
  if (hovered && io.MouseWheel != 0.0f) {
    orbit_distance_ =
        glm::clamp(orbit_distance_ * (1.0f - io.MouseWheel * 0.1f),
                   kMinOrbitDistance, kMaxOrbitDistance);
  }
  camera_transform_.SetRotation(rotation);
  camera_transform_.SetPosition(orbit_target_ - axes[2] * orbit_distance_);
}

bool ParticleEditor::RenderModules() {
  bool changed = false;
  // Half of the pane for labels, as ui::field::PrefixLabel expects.
  ImGui::PushItemWidth(ImGui::GetContentRegionAvail().x);
  changed |= RenderMain();
  changed |= RenderEmission();
  changed |= RenderShape();
  changed |= RenderVelocity();
  changed |= RenderForce();
  changed |= RenderDrag();
  changed |= RenderColorOverLifetime();
  changed |= RenderSizeOverLifetime();
  changed |= RenderRotationOverLifetime();
  changed |= RenderNoise();
  changed |= RenderCollision();
  changed |= RenderSubEmitters();
  changed |= RenderTextureSheet();
  changed |= RenderTrails();
  changed |= RenderRenderer();
  ImGui::PopItemWidth();
  return changed;
}

bool ParticleEditor::RenderMain() {
  bool changed = false;
  if (!ModuleHeader("Main", nullptr, changed, true)) {
    return changed;
  }
  ModuleBody body("main", true);
  ParticleMainModule& main = effect_->main;
  ParticleValueOptions over_duration;
  over_duration.time_axis = "effect duration";

  changed |=
      FloatField("Duration", main.duration, 0.05f, 0.01f, 3600.0f, "%.2f s");
  changed |= BoolField("Looping", main.looping);
  ImGui::BeginDisabled(!main.looping);
  changed |= BoolField("Prewarm", main.prewarm);
  ImGui::EndDisabled();
  changed |= FloatField("Start Delay", main.start_delay, 0.01f, 0.0f, 3600.0f,
                        "%.2f s");

  ParticleValueOptions lifetime = over_duration;
  lifetime.min = 0.001f;
  lifetime.max = 3600.0f;
  changed |=
      ParticleValueField("Start Lifetime", main.start_lifetime, lifetime);
  changed |= ParticleValueField("Start Speed", main.start_speed, over_duration);
  ParticleValueOptions size = over_duration;
  size.speed = 0.01f;
  changed |= ParticleValueField("Start Size", main.start_size, size);
  ParticleValueOptions rotation = over_duration;
  rotation.speed = 1.0f;
  rotation.format = "%.1f deg";
  changed |=
      ParticleValueField("Start Rotation", main.start_rotation, rotation);
  changed |=
      ParticleColorField("Start Color", main.start_color, "effect duration");

  changed |= FloatField("Gravity Modifier", main.gravity_modifier, 0.01f);
  changed |=
      EnumField("Simulation Space", main.simulation_space, "Local\0World\0");
  changed |= FloatField("Simulation Speed", main.simulation_speed, 0.01f, 0.0f,
                        100.0f);
  changed |= CountField("Max Particles", main.max_particles, 1, 100000);
  changed |= CountField("Random Seed", main.random_seed, 0, 1000000000);
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip("0 picks a new seed every time the effect plays");
  }
  changed |=
      EnumField("Stop Action", main.stop_action, "None\0Destroy Entity\0");
  return changed;
}

bool ParticleEditor::RenderEmission() {
  bool changed = false;
  ParticleEmissionModule& emission = effect_->emission;
  if (!ModuleHeader("Emission", &emission.enabled, changed, true)) {
    return changed;
  }
  ModuleBody body("emission", emission.enabled);
  ParticleValueOptions rate;
  rate.speed = 0.1f;
  rate.min = 0.0f;
  rate.max = 100000.0f;
  rate.time_axis = "effect duration";
  changed |=
      ParticleValueField("Rate over Time", emission.rate_over_time, rate);
  changed |= ParticleValueField("Rate over Distance",
                                emission.rate_over_distance, rate);
  if (effect_->main.simulation_space == ParticleSpace::Local) {
    Hint("Rate over Distance needs World simulation space.");
  }

  ImGui::SeparatorText("Bursts");
  int remove = -1;
  for (size_t i = 0; i < emission.bursts.size(); i++) {
    ParticleBurst& burst = emission.bursts[i];
    ImGui::PushID(static_cast<int>(i));
    char title[48];
    std::snprintf(title, sizeof(title), "Burst at %.2f s###burst", burst.time);
    bool open = ImGui::TreeNodeEx(title, ImGuiTreeNodeFlags_DefaultOpen |
                                             ImGuiTreeNodeFlags_AllowOverlap);
    ImGui::SameLine();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() +
                         ImGui::GetContentRegionAvail().x -
                         ImGui::GetFrameHeight());
    if (ImGui::SmallButton(ICON_LC_TRASH_2)) {
      remove = static_cast<int>(i);
    }
    if (open) {
      changed |= FloatField("Time", burst.time, 0.01f, 0.0f, 3600.0f, "%.2f s");
      ParticleValueOptions count;
      count.speed = 0.25f;
      count.min = 0.0f;
      count.max = 100000.0f;
      count.format = "%.0f";
      count.time_axis = "effect duration";
      changed |= ParticleValueField("Count", burst.count, count);
      changed |= IntField("Cycles", burst.cycles, 0, 10000);
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("0 repeats until the cycle ends");
      }
      changed |= FloatField("Interval", burst.interval, 0.01f, 0.01f, 3600.0f,
                            "%.2f s");
      changed |= SliderField("Probability", burst.probability, 0.0f, 1.0f);
      ImGui::TreePop();
    }
    ImGui::PopID();
  }
  if (remove >= 0) {
    emission.bursts.erase(emission.bursts.begin() + remove);
    changed = true;
  }
  if (ImGui::Button(ICON_LC_PLUS "  Add Burst")) {
    emission.bursts.emplace_back();
    changed = true;
  }
  return changed;
}

bool ParticleEditor::RenderShape() {
  bool changed = false;
  ParticleShapeModule& shape = effect_->shape;
  if (!ModuleHeader("Shape", &shape.enabled, changed, true)) {
    return changed;
  }
  ModuleBody body("shape", shape.enabled);
  changed |= EnumField("Type", shape.type,
                       "Point\0Sphere\0Hemisphere\0Cone\0Box\0Circle\0Edge\0");
  switch (shape.type) {
    case ParticleShapeType::Point:
      break;
    case ParticleShapeType::Sphere:
    case ParticleShapeType::Hemisphere:
      changed |= FloatField("Radius", shape.radius, 0.01f, 0.0f, 1000.0f);
      changed |=
          SliderField("Radius Thickness", shape.radius_thickness, 0.0f, 1.0f);
      break;
    case ParticleShapeType::Cone:
      changed |= SliderField("Angle", shape.angle, 0.0f, 90.0f);
      changed |= FloatField("Radius", shape.radius, 0.01f, 0.0f, 1000.0f);
      changed |=
          SliderField("Radius Thickness", shape.radius_thickness, 0.0f, 1.0f);
      changed |= SliderField("Arc", shape.arc, 0.0f, 360.0f);
      break;
    case ParticleShapeType::Box:
      changed |= Vec3Field("Size", shape.box_size);
      break;
    case ParticleShapeType::Circle:
      changed |= FloatField("Radius", shape.radius, 0.01f, 0.0f, 1000.0f);
      changed |=
          SliderField("Radius Thickness", shape.radius_thickness, 0.0f, 1.0f);
      changed |= SliderField("Arc", shape.arc, 0.0f, 360.0f);
      break;
    case ParticleShapeType::Edge:
      changed |= FloatField("Half Length", shape.radius, 0.01f, 0.0f, 1000.0f);
      break;
  }
  changed |= Vec3Field("Position", shape.position);
  changed |= Vec3Field("Rotation", shape.rotation, 0.5f);
  changed |= Vec3Field("Scale", shape.scale);
  changed |=
      SliderField("Randomize Direction", shape.randomize_direction, 0.0f, 1.0f);
  changed |=
      SliderField("Spherize Direction", shape.spherize_direction, 0.0f, 1.0f);
  Hint("Shapes emit along +Y.");
  return changed;
}

bool ParticleEditor::RenderVelocity() {
  bool changed = false;
  ParticleVelocityModule& velocity = effect_->velocity;
  if (!ModuleHeader("Velocity over Lifetime", &velocity.enabled, changed)) {
    return changed;
  }
  ModuleBody body("velocity", velocity.enabled);
  changed |= ParticleValueField("X", velocity.x);
  changed |= ParticleValueField("Y", velocity.y);
  changed |= ParticleValueField("Z", velocity.z);
  changed |= EnumField("Space", velocity.space, "Local\0World\0");
  changed |= ParticleValueField("Radial", velocity.radial);
  changed |= ParticleValueField("Speed Multiplier", velocity.speed_multiplier);
  return changed;
}

bool ParticleEditor::RenderForce() {
  bool changed = false;
  ParticleForceModule& force = effect_->force;
  if (!ModuleHeader("Force over Lifetime", &force.enabled, changed)) {
    return changed;
  }
  ModuleBody body("force", force.enabled);
  changed |= ParticleValueField("X", force.x);
  changed |= ParticleValueField("Y", force.y);
  changed |= ParticleValueField("Z", force.z);
  changed |= EnumField("Space", force.space, "Local\0World\0");
  return changed;
}

bool ParticleEditor::RenderDrag() {
  bool changed = false;
  ParticleDragModule& drag = effect_->drag;
  if (!ModuleHeader("Drag and Speed Limit", &drag.enabled, changed)) {
    return changed;
  }
  ModuleBody body("drag", drag.enabled);
  ParticleValueOptions options;
  options.min = 0.0f;
  options.max = 1000.0f;
  changed |= ParticleValueField("Drag", drag.drag, options);
  changed |= BoolField("Multiply by Size", drag.multiply_by_size);
  changed |= FloatField("Speed Limit", drag.speed_limit, 0.05f, 0.0f, 10000.0f);
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip("0 disables the limit");
  }
  changed |= SliderField("Limit Dampen", drag.limit_dampen, 0.0f, 1.0f);
  return changed;
}

bool ParticleEditor::RenderColorOverLifetime() {
  bool changed = false;
  ParticleColorOverLifetimeModule& module = effect_->color_over_lifetime;
  if (!ModuleHeader("Color over Lifetime", &module.enabled, changed)) {
    return changed;
  }
  ModuleBody body("color", module.enabled);
  changed |= ParticleColorField("Color", module.color);
  Hint("Multiplies the start color.");
  return changed;
}

bool ParticleEditor::RenderSizeOverLifetime() {
  bool changed = false;
  ParticleSizeOverLifetimeModule& module = effect_->size_over_lifetime;
  if (!ModuleHeader("Size over Lifetime", &module.enabled, changed)) {
    return changed;
  }
  ModuleBody body("size", module.enabled);
  changed |= ParticleValueField("Size", module.size);
  Hint("Multiplies the start size.");
  return changed;
}

bool ParticleEditor::RenderRotationOverLifetime() {
  bool changed = false;
  ParticleRotationOverLifetimeModule& module = effect_->rotation_over_lifetime;
  if (!ModuleHeader("Rotation over Lifetime", &module.enabled, changed)) {
    return changed;
  }
  ModuleBody body("rotation", module.enabled);
  ParticleValueOptions options;
  options.speed = 1.0f;
  options.format = "%.1f deg/s";
  changed |=
      ParticleValueField("Angular Velocity", module.angular_velocity, options);
  return changed;
}

bool ParticleEditor::RenderNoise() {
  bool changed = false;
  ParticleNoiseModule& noise = effect_->noise;
  if (!ModuleHeader("Noise", &noise.enabled, changed)) {
    return changed;
  }
  ModuleBody body("noise", noise.enabled);
  changed |= ParticleValueField("Strength", noise.strength);
  changed |= FloatField("Frequency", noise.frequency, 0.01f, 0.0001f, 100.0f);
  changed |= FloatField("Scroll Speed", noise.scroll_speed, 0.01f);
  changed |= IntField("Octaves", noise.octaves, 1, 4);
  changed |=
      SliderField("Octave Multiplier", noise.octave_multiplier, 0.0f, 1.0f);
  changed |= SliderField("Octave Scale", noise.octave_scale, 1.0f, 4.0f);
  return changed;
}

bool ParticleEditor::RenderCollision() {
  bool changed = false;
  ParticleCollisionModule& collision = effect_->collision;
  if (!ModuleHeader("Collision", &collision.enabled, changed)) {
    return changed;
  }
  ModuleBody body("collision", collision.enabled);
  changed |= EnumField("Mode", collision.mode, "World\0Plane\0");
  if (collision.mode == ParticleCollisionMode::Plane) {
    changed |= FloatField("Plane Height", collision.plane_height, 0.01f);
  } else {
    Hint(
        "World collides with physics bodies, which only exist in play "
        "mode. Use Plane to see bounces in this preview.");
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted("Collides With");
    int mask = collision.collision_mask;

    const struct {
      const char* name;
      int bit;
    } groups[] = {{"Default", CollisionGroupDefault},
                  {"Terrain", CollisionGroupTerrain},
                  {"Building", CollisionGroupBuilding},
                  {"Character", CollisionGroupCharacter}};

    for (const auto& group : groups) {
      ImGui::SameLine();
      if (ImGui::CheckboxFlags(group.name, &mask, group.bit)) {
        collision.collision_mask = static_cast<uint16_t>(mask);
        changed = true;
      }
    }
  }
  changed |= SliderField("Bounce", collision.bounce, 0.0f, 1.5f);
  changed |= SliderField("Dampen", collision.dampen, 0.0f, 1.0f);
  changed |= SliderField("Lifetime Loss", collision.lifetime_loss, 0.0f, 1.0f);
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip("1 kills the particle on contact");
  }
  changed |= SliderField("Radius Scale", collision.radius_scale, 0.0f, 2.0f);
  changed |= FloatField("Min Kill Speed", collision.min_kill_speed, 0.01f, 0.0f,
                        1000.0f);
  return changed;
}

bool ParticleEditor::RenderSubEmitters() {
  bool changed = false;
  ParticleSubEmitterModule& module = effect_->sub_emitters;
  if (!ModuleHeader("Sub Emitters", &module.enabled, changed)) {
    return changed;
  }
  ModuleBody body("sub_emitters", module.enabled);
  int remove = -1;
  for (size_t i = 0; i < module.emitters.size(); i++) {
    ParticleSubEmitter& sub = module.emitters[i];
    ImGui::PushID(static_cast<int>(i));
    char title[32];
    std::snprintf(title, sizeof(title), "Sub Emitter %zu###sub", i + 1);
    bool open = ImGui::TreeNodeEx(title, ImGuiTreeNodeFlags_DefaultOpen |
                                             ImGuiTreeNodeFlags_AllowOverlap);
    ImGui::SameLine();
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() +
                         ImGui::GetContentRegionAvail().x -
                         ImGui::GetFrameHeight());
    if (ImGui::SmallButton(ICON_LC_TRASH_2)) {
      remove = static_cast<int>(i);
    }
    if (open) {
      changed |= EnumField("Trigger", sub.trigger, "Birth\0Death\0Collision\0");
      changed |= AssetField("Effect", AssetType::ParticleEffect, sub.effect);
      if (sub.effect == handle_) {
        Hint("An effect cannot spawn itself.");
      }
      changed |= CountField("Count", sub.count, 1, 10000);
      changed |= SliderField("Probability", sub.probability, 0.0f, 1.0f);
      changed |=
          SliderField("Inherit Velocity", sub.inherit_velocity, 0.0f, 1.0f);
      changed |= BoolField("Inherit Color", sub.inherit_color);
      ImGui::TreePop();
    }
    ImGui::PopID();
  }
  if (remove >= 0) {
    module.emitters.erase(module.emitters.begin() + remove);
    changed = true;
  }
  if (ImGui::Button(ICON_LC_PLUS "  Add Sub Emitter")) {
    module.emitters.emplace_back();
    changed = true;
  }
  Hint("Sub emitters simulate in world space and nest three levels deep.");
  return changed;
}

bool ParticleEditor::RenderTextureSheet() {
  bool changed = false;
  ParticleTextureSheetModule& sheet = effect_->texture_sheet;
  if (!ModuleHeader("Texture Sheet Animation", &sheet.enabled, changed)) {
    return changed;
  }
  ModuleBody body("texture_sheet", sheet.enabled);
  changed |= IntField("Tiles X", sheet.tiles_x, 1, 64);
  changed |= IntField("Tiles Y", sheet.tiles_y, 1, 64);
  changed |= BoolField("Single Row", sheet.single_row);
  if (sheet.single_row) {
    changed |= BoolField("Random Row", sheet.random_row);
    if (!sheet.random_row) {
      changed |= IntField("Row", sheet.row, 0, std::max(sheet.tiles_y - 1, 0));
    }
  }
  changed |= ParticleValueField("Frame over Time", sheet.frame_over_time);
  ParticleValueOptions start;
  start.speed = 0.25f;
  start.min = 0.0f;
  start.max = 4096.0f;
  start.format = "%.0f";
  changed |= ParticleValueField("Start Frame", sheet.start_frame, start);
  changed |= FloatField("Cycles", sheet.cycles, 0.05f, 0.0f, 1000.0f);
  return changed;
}

bool ParticleEditor::RenderTrails() {
  bool changed = false;
  ParticleTrailModule& trails = effect_->trails;
  if (!ModuleHeader("Trails", &trails.enabled, changed)) {
    return changed;
  }
  ModuleBody body("trails", trails.enabled);
  changed |= SliderField("Ratio", trails.ratio, 0.0f, 1.0f);
  ParticleValueOptions lifetime;
  lifetime.min = 0.01f;
  lifetime.max = 600.0f;
  lifetime.format = "%.2f s";
  lifetime.time_axis = "effect duration";
  changed |= ParticleValueField("Lifetime", trails.lifetime, lifetime);
  changed |= FloatField("Min Vertex Distance", trails.min_vertex_distance,
                        0.005f, 0.001f, 100.0f);
  changed |= IntField("Max Points", trails.max_points, 2, 256);
  changed |= BoolField("Die with Particle", trails.die_with_particle);
  changed |= BoolField("Size affects Width", trails.size_affects_width);
  changed |= BoolField("Inherit Particle Color", trails.inherit_particle_color);
  ParticleValueOptions width;
  width.time_axis = "trail, head to tail";
  changed |=
      ParticleValueField("Width over Trail", trails.width_over_trail, width);
  changed |= ParticleColorField("Color over Trail", trails.color_over_trail,
                                "trail, head to tail");
  changed |= AssetField("Texture", AssetType::Texture, trails.texture);
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip("Empty uses the renderer texture");
  }
  return changed;
}

bool ParticleEditor::RenderRenderer() {
  bool changed = false;
  if (!ModuleHeader("Renderer", nullptr, changed, true)) {
    return changed;
  }
  ModuleBody body("renderer", true);
  ParticleRendererModule& renderer = effect_->renderer;
  changed |= EnumField("Render Mode", renderer.render_mode,
                       "Billboard\0Stretched Billboard\0Horizontal Billboard\0"
                       "Vertical Billboard\0None (trails only)\0Mesh\0");

  if (renderer.render_mode == ParticleRenderMode::Mesh) {
    // Drawn by the scene's mesh passes: lit, shadowed, never blended.
    changed |= AssetField("Model", AssetType::Model, renderer.mesh_model);
    changed |= IntField("Mesh Index", renderer.mesh_index, 0, 4096);
    changed |=
        AssetField("Material", AssetType::Material, renderer.mesh_material);
    if (ImGui::IsItemHovered()) {
      ImGui::SetTooltip("Empty uses the mesh's own material");
    }
    changed |= EnumField("Rotation Axis", renderer.mesh_axis_mode,
                         "Random per particle\0Custom\0");
    if (renderer.mesh_axis_mode == ParticleMeshAxis::Custom) {
      changed |= Vec3Field("Axis", renderer.mesh_axis);
    }
    changed |= BoolField("Cast Shadows", renderer.mesh_shadows);
    Hint(
        "Size scales the mesh and color tints its material. Rotation "
        "turns it around the axis. Opaque materials ignore alpha.");
    return changed;
  }

  changed |= AssetField("Texture", AssetType::Texture, renderer.texture);
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip("Empty uses a built-in soft dot");
  }
  changed |= EnumField("Blend Mode", renderer.blend_mode,
                       "Alpha\0Additive\0Premultiplied\0");
  if (renderer.render_mode == ParticleRenderMode::StretchedBillboard) {
    changed |=
        FloatField("Length Scale", renderer.length_scale, 0.01f, 0.0f, 1000.0f);
    changed |=
        FloatField("Speed Scale", renderer.speed_scale, 0.005f, 0.0f, 1000.0f);
  }
  changed |= EnumField("Sort Mode", renderer.sort_mode,
                       "None\0By Distance\0Oldest First\0Youngest First\0");
  changed |=
      FloatField("Soft Distance", renderer.soft_distance, 0.01f, 0.0f, 100.0f);
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip("Fade out where particles meet geometry. 0 disables.");
  }
  changed |= FloatField("Glow", renderer.glow, 0.005f, 0.0f, 1.0f);
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip(
        "Share of the color the particles and their trails send to bloom "
        "when bloom is Selective. Mesh particles glow through their "
        "material instead.");
  }
  return changed;
}

}  // namespace wiesel::editor
