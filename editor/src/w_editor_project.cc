//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "w_editor.h"

#include "asset/w_asset_manager.h"
#include "asset/w_model_loader.h"
#include "audio/w_audio.h"
#include "game/w_game_export.h"
#include "game/w_game_loader.h"
#include "scene/w_prefab.h"
#include "scene/w_scene_manager.h"
#include "scene/w_scene_serializer.h"
#include "script/w_scriptmanager.h"
#include "util/w_dialogs.h"
#include "util/w_discord_rpc.h"
#include <urkern/platform.h>
#include "networking/w_matchmaking_manager.h"
#include "w_engine.h"
#include "w_project_loader.h"
#include "w_thumbnail_cache.h"
#include "w_undo.h"

namespace wiesel::editor {

Scene* scene();

// Save a scene to disk, preserving the asset_handle field.
static bool SaveSceneToFile(Scene* s,
                            const std::filesystem::path& path) {
  nlohmann::json root = nlohmann::json::parse(scene_serializer::SerializeToString(*s));

  // Preserve existing asset_handle from the file
  {
    std::ifstream existing(path);
    if (existing.is_open()) {
      try {
        nlohmann::json old_json;
        existing >> old_json;
        std::string handle_str = old_json.value("asset_handle", "");
        if (!handle_str.empty()) {
          root["asset_handle"] = handle_str;
        }
      } catch (const std::exception& e) {
        DCON_LOG_ERROR("Failed to read scene: {}", e.what());
      }
    }
  }

  std::ofstream file(path);
  if (!file.is_open()) {
    return false;
  }
  file << root.dump(2);
  return true;
}

void EditorLayer::NewProject() {
  dialogs::SelectFolderDialog([this](const std::string& folder) {
    if (folder.empty()) {
      return;
    }

    // Ask for project name via a simple approach: use folder name
    std::filesystem::path dir(folder);
    std::string name = dir.filename().string();

    if (Project::Create(dir, name)) {
      auto [result, proj] = Project::Load(dir / (name + ".wiesel"));
      if (result == ProjectLoadResult::Success && proj) {
        ResetForProjectSwitch();

        active_project_ = std::move(proj);
        Engine::SetGameInfo(
            std::make_shared<GameInfo>(active_project_->GetGameInfo()));
        auto project = active_project_;

        // Mount project assets
        GameLoader::MountAssets(project->GetAssetsDirectory());

        // Create the default scene file
        current_scene_path_ = "app://scenes/main.wscene";
        SaveScene();

        ScanProjectAssets();
        Engine::script_manager().ReloadAsync();
        RecentProjects::Add(
            std::filesystem::absolute(dir / (name + ".wiesel")).string());
        UpdateWindowTitle();
        DCON_LOG_INFO("Created project: {} at {}", name, folder);
      }
    }
  });
}

void EditorLayer::OpenProject() {
  dialogs::OpenFileDialog({{"Wiesel Project", "wiesel"}},
                          [this](const std::string& file) {
                            if (file.empty()) {
                              return;
                            }
                            LoadProjectFromPath(file);
                          });
}

void EditorLayer::SaveProject() {
  auto project = active_project_;
  if (project) {
    // Capture current render options into project settings
    GameLoader::CaptureRenderOptions(project->GetGameInfo().render_options);

    // Save editor camera state
    auto& ec = project->GetSettings().editor_camera;
    ec.position = editor_camera_transform_.GetPosition();
    ec.yaw = editor_yaw_;
    ec.pitch = editor_pitch_;
    ec.speed = camera_speed_;
    ec.sensitivity = mouse_sensitivity_;
    ec.mode = (editor_camera_mode_ == EditorCameraMode::Mode2D) ? 1 : 0;
    ec.zoom_2d = editor_2d_zoom_;
    ec.fov = editor_camera_.field_of_view;

    project->Save();
    DCON_LOG_INFO("Project saved");
  }
}

void EditorLayer::NewScene() {
  if (!active_project_) {
    return;
  }

  // Leave play mode first, so the auto-save below captures the authored scene
  // rather than whatever the simulation had moved.
  StopPlayingAndRestore();
  AutoSave();

  Engine::vfs()->CreateDirectory("app://scenes");

  std::string base_name = "new_scene";
  std::string vfs_path = "app://scenes/" + base_name + ".wscene";
  int counter = 1;
  while (Engine::vfs()->FileExists(vfs_path)) {
    vfs_path = "app://scenes/" + base_name + "_" + std::to_string(counter++) +
               ".wscene";
  }

  ClearScene();
  current_scene_path_ = vfs_path;
  SaveScene();
  ScanProjectAssets();
  UpdateWindowTitle();
}

void EditorLayer::OpenScene(const std::string& vfs_path) {
  StopPlayingAndRestore();
  AutoSave();
  command_stack_.Clear();

  AssetHandle scene_handle = GameLoader::ImportAsset(
      VirtualFileSystem::Stem(vfs_path), AssetType::Scene, vfs_path);
  Engine::scene_manager().LoadScene(scene_handle);

  current_scene_path_ = vfs_path;
  scene_dirty_ = false;

  // Track last opened scene in project
  if (std::shared_ptr<Project> p = active_project_) {
    if (scene_handle.IsValid()) {
      p->GetSettings().last_scene = scene_handle;
    }
    p->Save();
  }

  UpdateWindowTitle();
}

void EditorLayer::SaveScene() {
  if (!CanSaveScene()) {
    return;
  }

  if (current_scene_path_.empty()) {
    SaveSceneAs();
    return;
  }

  // Ensure parent directory exists
  Engine::vfs()->CreateDirectory(
      VirtualFileSystem::Parent(current_scene_path_));

  // Resolve VFS to physical for SaveSceneToFile (needs std::ofstream)
  auto physical = Engine::vfs()->ResolvePhysicalPath(current_scene_path_);
  if (!physical) {
    DCON_LOG_ERROR("Cannot resolve scene path: {}", current_scene_path_);
    return;
  }

  if (SaveSceneToFile(scene(), *physical)) {
    scene_dirty_ = false;
    UpdateWindowTitle();
    auto_save_timer_ = 0.0f;

    if (active_project_) {
      active_project_->Save();

      scene()->SetAssetHandle(GameLoader::ImportAsset(
          VirtualFileSystem::Stem(current_scene_path_), AssetType::Scene,
          current_scene_path_));
    }
  }
}

void EditorLayer::SaveSceneAs() {
  if (!CanSaveScene()) {
    return;
  }

  file_picker_.OpenSave("Save Scene As", ".wscene",
                        [this](const std::string& vfs_path) {
                          current_scene_path_ = vfs_path;
                          SaveScene();
                          ScanProjectAssets();
                        });
}

void EditorLayer::ClearScene() {
  command_stack_.Clear();
  // Stop playing if active
  if (editor_state_ == EditorState::Playing) {
    editor_state_ = EditorState::Edit;
  }

  selected_entity_ = kInvalidEntityRef;

  // Remove all entities
  Scene* scene = editor::scene();
  auto& hierarchy = scene->GetSceneHierarchy();
  std::vector<entt::entity> to_remove(hierarchy.begin(), hierarchy.end());
  for (auto entity_id : to_remove) {
    Entity entity(entity_id, scene);
    scene->RemoveEntity(entity);
  }
  scene->ProcessDestroyQueue();
  scene->ResetPhysicsWorld();
  scene->SetAssetHandle({});
  scene_dirty_ = false;
}

void EditorLayer::UpdateWindowTitle() {
  std::string title = "Wiesel Editor";
  auto project = active_project_;
  if (project) {
    title += " - " + project->GetSettings().name;
  }
  if (editing_prefab_) {
    title += " - [Prefab] " + editing_prefab_path_;
  } else if (!current_scene_path_.empty()) {
    title += " - " + VirtualFileSystem::Stem(current_scene_path_);
  }
  if (scene_dirty_) {
    title += " *";
  }
  Engine::window()->SetTitle(title);
}

bool EditorLayer::CanSaveScene() {
  // Play mode mutates the scene in place: physics has moved every dynamic
  // body, scripts have spawned and destroyed entities, and transforms hold
  // interpolated render poses rather than authored ones. RestoreSnapshot
  // throws all of that away on stop, so writing it to disk would overwrite
  // the authored scene with simulation output.
  //
  // Checked here rather than only at the call sites, because every menu item,
  // palette entry and shortcut would otherwise have to remember, and one of
  // them did not.
  if (editor_state_ != EditorState::Edit) {
    DCON_LOG_ERROR(
        "Cannot save while playing. Stop play mode first; the running scene "
        "is simulation state and is discarded on stop.");
    return false;
  }
  return true;
}

void EditorLayer::StopPlayingAndRestore() {
  if (editor_state_ == EditorState::Edit) {
    return;
  }
  editor_state_ = EditorState::Edit;
  Engine::network().Disconnect();
  Engine::network().StopServer();
  Engine::matchmaking().Disconnect();
  Engine::window()->SetCursorMode(CursorModeNormal);
  Engine::window()->SetCursorCaptureSource(CursorCaptureSource::None);
  RestoreSnapshot();
  // After the scripts have ended, which may start a last sound.
  Engine::audio().StopAll();
  Engine::window()->StopRumble();
}

void EditorLayer::AutoSave() {
  // Same rule as an explicit save: never write simulation state to disk. The
  // timed call site already runs only in edit mode, but NewScene and
  // OpenScene also auto-save on the way out and can be reached while playing.
  if (!CanSaveScene()) {
    return;
  }
  if (!scene_dirty_ || current_scene_path_.empty()) {
    return;
  }

  auto physical = Engine::vfs()->ResolvePhysicalPath(current_scene_path_);
  if (!physical) {
    return;
  }
  if (SaveSceneToFile(scene(), *physical)) {
    scene_dirty_ = false;
    auto_save_timer_ = 0.0f;
    UpdateWindowTitle();
    LOG_DEBUG("Auto-saved scene: {}", current_scene_path_);
  }
}

void EditorLayer::ResetForProjectSwitch() {
  if (editing_prefab_) {
    editing_prefab_ = false;
    editing_prefab_path_.clear();
    prefab_return_scene_path_.clear();
  }

  ClearScene();
  command_stack_.Clear();

  inspector_mode_ = InspectorMode::Entity;
  inspector_asset_handle_ = {};
  inspector_asset_read_only_ = false;

  show_slice_sprites_ = false;
  slice_texture_handle_ = {};

  current_scene_path_.clear();
  scene_dirty_ = false;
  prev_scene_dirty_ = false;
  auto_save_timer_ = 0.0f;

  asset_browser_panel_.Reset();

  if (ThumbnailCache* thumbs = ThumbnailCache::Get()) {
    thumbs->Clear();
  }

  Engine::asset_manager().ClearByPathPrefix("app://");
}

void EditorLayer::LoadProjectFromPath(const std::filesystem::path& path) {
  namespace fs = std::filesystem;

  auto [load_result, proj] = Project::Load(path);
  if (load_result != ProjectLoadResult::Success || !proj) {
    return;
  }

  ResetForProjectSwitch();

  active_project_ = std::move(proj);
  Engine::SetGameInfo(
      std::make_shared<GameInfo>(active_project_->GetGameInfo()));
  std::shared_ptr<Project> project = active_project_;
  RefreshGitBranch();

  // Remove startup FPS cap now that a project is loaded
  app_.SetMaxFPS(0.0f);

  ProjectLoader::LoadAll(*project, false);

  // Start watching app directory for script hot reload
  std::optional<std::filesystem::path> app_dir =
      Engine::vfs()->GetPhysicalPath("app://");
  if (app_dir.has_value()) {
    script_watcher_.SetExtensionFilter(".cs");
    script_watcher_.Watch(*app_dir, true);

    // Watch for UI file hot reload (.rml/.rcss)
    ui_file_watcher_.SetPatternFilter("\\.(rml|rcss)$");
    ui_file_watcher_.Watch(*app_dir, true);

    // Watch for any filesystem changes to refresh the asset browser
    asset_dir_watcher_.Watch(*app_dir, true);

    shader_watcher_.SetExtensionFilter(".wshader");
    shader_watcher_.Watch(*app_dir, true);
  }

  // Open last scene or start scene (prefer last_scene, fall back to start)
  auto resolve_scene_vfs = [](const AssetHandle& handle) -> std::string {
    if (!handle.IsValid()) {
      return "";
    }
    const AssetMetadata* meta = Engine::asset_manager().GetMetadata(handle);
    if (!meta || meta->virtual_source_path.empty()) {
      return "";
    }
    return meta->virtual_source_path;
  };

  std::string scene_to_open =
      resolve_scene_vfs(project->GetSettings().last_scene);
  if (scene_to_open.empty()) {
    scene_to_open = resolve_scene_vfs(project->GetGameInfo().start_scene);
  }

  if (!scene_to_open.empty()) {
    OpenScene(scene_to_open);
  }

  // Restore editor camera state
  {
    ProjectSettings::EditorCameraState& ec =
        project->GetSettings().editor_camera;
    editor_camera_transform_.SetPosition(ec.position);
    editor_camera_transform_.SetRotation(ec.pitch, ec.yaw, 0.0f);
    editor_yaw_ = ec.yaw;
    editor_pitch_ = ec.pitch;
    camera_speed_ = ec.speed;
    mouse_sensitivity_ = ec.sensitivity;
    editor_camera_.field_of_view = ec.fov;
    editor_2d_zoom_ = ec.zoom_2d;

    if (ec.mode == 1) {
      editor_camera_mode_ = EditorCameraMode::Mode2D;
      editor_camera_.projection_mode = ProjectionMode::Orthographic;
      editor_camera_.ortho_size = ec.zoom_2d;
    } else {
      editor_camera_mode_ = EditorCameraMode::Free;
      editor_camera_.projection_mode = ProjectionMode::Perspective;
    }
    editor_camera_.view_changed = true;
    editor_camera_.resource_pipeline_version = 0;
  }

  RecentProjects::Add(fs::absolute(path).string());
  UpdateWindowTitle();
#ifdef WIESEL_DISCORD_RPC
  Engine::discord_rpc().SetPresence("Working on " + project->GetSettings().name,
                                    "Editing", "wiesel_logo", "Wiesel Engine");
#endif
  DCON_LOG_INFO("Opened project: {}", project->GetSettings().name);
}

void EditorLayer::ScanProjectAssets() {
  std::shared_ptr<wiesel::Project> project = active_project_;
  if (project) {
    ProjectLoader::ScanAssets(*project);
    project->Save();

    ThumbnailCache::Get()->RemoveStale();

    // Clear stale skybox reference if its asset was deleted
    AssetHandle sky = scene()->GetSkyboxAsset();
    if (sky.IsValid() && !Engine::asset_manager().HasAsset(sky)) {
      scene()->SetSkyboxAsset({});
    }

    // Recompile scripts if any .cs files changed
    Engine::script_manager().ReloadAsync();
  }
}

void EditorLayer::OpenPrefabForEditing(const std::string& vfs_path) {
  namespace fs = std::filesystem;

  // Save current scene state
  AutoSave();
  prefab_return_scene_path_ = current_scene_path_;

  // Clear scene and load prefab as a temporary scene
  ClearScene();
  Scene* scene = editor::scene();
  AssetHandle prefab_handle =
      Engine::asset_manager().FindBySourcePath(vfs_path);
  Entity root = Prefab::LoadForEditing(*scene, prefab_handle);
  if (root.handle() == entt::null) {
    DCON_LOG_ERROR("Failed to open prefab for editing: {}", vfs_path);
    // Restore previous scene
    if (!prefab_return_scene_path_.empty()) {
      OpenScene(prefab_return_scene_path_);
    }
    return;
  }

  editing_prefab_ = true;
  editing_prefab_path_ = vfs_path;
  current_scene_path_.clear();
  scene_dirty_ = false;
  UpdateWindowTitle();

  // Setup camera components
  for (entt::entity entity : scene->GetAllEntitiesWith<CameraComponent>()) {
    auto& cam = scene->GetComponent<CameraComponent>(entity);
    Engine::renderer()->SetupCameraComponent(cam);
  }

  DCON_LOG_INFO("Editing prefab: {}", vfs_path);
}

void EditorLayer::SavePrefab() {
  if (!editing_prefab_ || editing_prefab_path_.empty()) {
    return;
  }

  // Find the root entity (first in hierarchy - the prefab root)
  std::vector<entt::entity>& hierarchy = scene()->GetSceneHierarchy();
  if (hierarchy.empty()) {
    DCON_LOG_ERROR("Cannot save prefab: scene is empty");
    return;
  }

  // Resolve VFS path to physical path
  auto physical = Engine::vfs()->ResolvePhysicalPath(editing_prefab_path_);
  if (!physical) {
    DCON_LOG_ERROR("Cannot resolve prefab path: {}", editing_prefab_path_);
    return;
  }

  Entity root(hierarchy[0], scene());
  if (Prefab::SaveToFile(root, *physical)) {
    scene_dirty_ = false;
    DCON_LOG_INFO("Prefab saved: {}", editing_prefab_path_);
  }
}

void EditorLayer::ClosePrefabEditor() {
  if (!editing_prefab_) {
    return;
  }

  editing_prefab_ = false;
  editing_prefab_path_.clear();

  // Return to previous scene
  if (!prefab_return_scene_path_.empty()) {
    OpenScene(prefab_return_scene_path_);
    prefab_return_scene_path_.clear();
  } else {
    ClearScene();
  }
}

void EditorLayer::ExportGame() {
  if (!active_project_) {
    return;
  }

  // Exporting mid-play would ship whatever the simulation had moved.
  StopPlayingAndRestore();

  // Save current scene first
  if (!current_scene_path_.empty()) {
    SaveScene();
  }
  SaveProject();

  dialogs::SelectFolderDialog([this](const std::string& selected_dir) {
    namespace fs = std::filesystem;
    if (selected_dir.empty()) {
      return;
    }

    fs::path export_dir =
        fs::path(selected_dir) / active_project_->GetSettings().name;
    ExportGame(export_dir);
  });
}

void EditorLayer::ExportGame(const std::filesystem::path& export_dir) {
  DCON_LOG_INFO("Exporting game to: {}", export_dir.string());
  // TOCHECK: the export itself runs from wiesel-runtime --export. Nobody has
  // used the menu entry since both share it.
  const std::expected<AssetExportSummary, std::string> result =
      wiesel::ExportGame(
          active_project_->GetGameInfo(), export_dir,
          {.runtime_dir = FindRuntimeDirectory(),
           .protect_scripts =
               editor_config_->Get<bool>(kProtectScriptsKey, true)});
  if (!result) {
    DCON_LOG_ERROR("Export: {}", result.error());
    return;
  }
  DCON_LOG_INFO("Export complete: {}", result->Describe());

  // Open the export directory
  urkern::OpenFileInDefaultEditor(export_dir);
}

void EditorLayer::InstantiateModelAsset(AssetHandle handle) {
  const auto* meta = Engine::asset_manager().GetMetadata(handle);
  if (!meta || meta->type != AssetType::Model) {
    return;
  }
  Entity entity = scene()->InstantiateModel(handle, meta->name);
  if (entity) {
    EntityRef ref = entity.ToRef();
    command_stack_.Execute(
        std::make_unique<EntityCreateCommand>(entity));
    selected_entity_ = ref;
    scene_dirty_ = true;
  }
}

}  // namespace wiesel::editor
