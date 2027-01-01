
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "w_engine.h"
#include "audio/w_audio.h"
#include "behavior/w_native_behavior.h"
#include "networking/w_matchmaking_manager.h"
#include "networking/w_network.h"
#include "networking/w_network_component_serializer.h"
#include "script/w_script_field_registry.h"
#include "networking/w_network_scene_manager.h"
#include "networking/w_replication_manager.h"
#include "networking/w_replication_packets.h"
#include "util/w_discord_rpc.h"

#include <thread>
#include "asset/w_asset_manager.h"
#include "asset/w_asset_registry.h"
#include "asset/w_model_loader.h"
#include "core/w_reflect_init.h"
#include "cursor/w_cursor.h"
#include "game/w_game_info.h"
#include "util/w_command.h"
#include "input/w_input.h"
#include "physics/w_mesh_collider_asset.h"
#include "rendering/w_primitives.h"
#include "rendering/w_sprite.h"
#include "rendering/w_sprite_asset.h"
#include "scene/w_component_serializer.h"
#include "scene/w_entity.h"
#include "scene/w_lights.h"
#include "scene/w_scene_manager.h"
#include "script/w_scriptmanager.h"
#include "ui/w_font.h"
#include "ui/w_ui_document.h"
#include "ui/w_ui_manager.h"
#include "util/w_crash_handler.h"
#include "util/w_dialogs.h"
#include <urkern/platform.h>
#include <urkern/thread_pool.h>
#include "util/w_user_config.h"
#include "window/w_sdlwindow.h"

namespace wiesel {

EngineProperties EngineProperties::OfExportedGame() {
  EngineProperties config;
  config.is_exported = true;
  config.game_info_path =
      urkern::GetExecutableDirectory() / kExportedGameInfo;
  config.user_data_path = urkern::GetUserDataDirectory(kUserDataName);
  return config;
}

EngineProperties Engine::properties_;
std::shared_ptr<Renderer> Engine::renderer_;
std::shared_ptr<AppWindow> Engine::window_;
std::shared_ptr<VirtualFileSystem> Engine::vfs_;
Application* Engine::application_;
std::unique_ptr<InputManager> Engine::input_manager_;
std::unique_ptr<AssetManager> Engine::asset_manager_;
std::unique_ptr<ScriptManager> Engine::script_manager_;
std::unique_ptr<NativeBehaviorRegistry> Engine::behavior_registry_;
std::unique_ptr<urkern::ThreadPool> Engine::thread_pool_;
std::unique_ptr<AudioManager> Engine::audio_manager_;
std::unique_ptr<NetworkManager> Engine::network_manager_;
std::unique_ptr<MatchmakingManager> Engine::matchmaking_manager_;
std::unique_ptr<NetworkSceneManager> Engine::network_scene_manager_;
std::unique_ptr<ReplicationManager> Engine::replication_manager_;
std::unique_ptr<SceneManager> Engine::scene_manager_;
std::unique_ptr<UIManager> Engine::ui_manager_;
std::unique_ptr<CursorManager> Engine::cursor_manager_;
DeveloperToolsSettings Engine::developer_tools_;
FrameProfiler Engine::profiler_;
std::shared_ptr<GameInfo> Engine::game_info_;
std::unique_ptr<UserConfig> Engine::game_config_;
AssetHandle Engine::primitive_cube_;
AssetHandle Engine::primitive_sphere_;
AssetHandle Engine::primitive_plane_;
AssetHandle Engine::primitive_cylinder_;
AssetHandle Engine::primitive_capsule_;
std::unique_ptr<DiscordRPC> Engine::discord_rpc_;

void Engine::InitEngine(const EngineProperties& props) {
  properties_ = props;

  // Opened before anything else logs, so the file captures the whole startup.
  // A release build on Windows sends stdout to NUL, which makes this the only
  // record of what happened on a player's machine.
  if (!props.user_data_path.empty()) {
    std::filesystem::path log_path = props.user_data_path / "logs" /
                                     "wiesel.log";
    Logger::SetFlushEveryLine(props.is_test_app);
    if (Logger::OpenFile(log_path)) {
      LOG_INFO("Logging to {}", log_path.string());
    }
  }

  LOG_INFO("Current work directory: {}",
           std::filesystem::current_path().string());
  LOG_INFO(" - engine_assets_path: {}", props.engine_assets_path.string());
  LOG_INFO(" - editor_enabled: {}", props.editor_enabled);
  LOG_INFO(" - editor_assets_path: {}", props.editor_assets_path.string());
  LOG_INFO(" - app_assets_path: {}", props.app_assets_path.string());
  LOG_INFO(" - project_path: {}", props.project_path.string());
  LOG_INFO(" - user_data_path: {}", props.user_data_path.string());
  asset_manager_ = std::make_unique<AssetManager>();

  InitializeVfs();
  InitializeReflection();
  InitializeComponentSerializers();
  InitializeAssetRegistry();
  input_manager_ = std::make_unique<InputManager>();
  behavior_registry_ = std::make_unique<NativeBehaviorRegistry>();

  // Thread pool for async asset loading: min(cpu_cores, 8)
  uint32_t pool_size = std::min(std::thread::hardware_concurrency(), 8u);
  if (pool_size == 0) {
    pool_size = 4;
  }
  thread_pool_ = std::make_unique<urkern::ThreadPool>(pool_size);
  LOG_INFO("Asset thread pool: {} workers", pool_size);

  network_manager_ = std::make_unique<NetworkManager>();
  network_manager_->Init();
  matchmaking_manager_ = std::make_unique<MatchmakingManager>();
  DeveloperConsole::Get().SetGuestCheck(&Engine::IsGuest);
  network_scene_manager_ = std::make_unique<NetworkSceneManager>();
  replication_manager_ = std::make_unique<ReplicationManager>();
  InitializeScriptFieldTypes();
  InitializeNetworkComponentSerializers();
  RegisterReplicationPackets(*network_manager_);
  scene_manager_ = std::make_unique<SceneManager>();
  audio_manager_ = std::make_unique<AudioManager>();
  // Nobody listens to a headless run, unless it is recorded.
  if (!props.headless || !props.record_audio_path.empty()) {
    audio_manager_->Init({.record_to = props.record_audio_path});
  }
  script_manager_ = std::make_unique<ScriptManager>();
  // It listens for connections, which is nothing for a player's computer.
  script_manager_->Init({.enable_debugger = !props.is_exported});

  // After Mono, deliberately. Mono installs its own signal handlers during
  // init and the last one installed runs first, so installing here means the
  // report is written before Mono's handler prints the managed stack.
  if (!properties_.user_data_path.empty()) {
    CrashHandler::Install(properties_.user_data_path / "crashes");
  }
  discord_rpc_ = std::make_unique<DiscordRPC>();
}

void Engine::InitWindow(const WindowProperties&& props) {
  window_ = std::make_shared<SdlAppWindow>(std::move(props));
  dialogs::Init();
}

void Engine::InitRenderer(const RendererProperties&& props) {
  if (window_ == nullptr) {
    LOG_ERROR("Window should be initialized before renderer!");
    abort();
  }
  renderer_ = std::make_shared<Renderer>(window_);
  renderer_->Initialize(std::move(props));
  RegisterPrimitives();
  ui_manager_ = std::make_unique<UIManager>();
  ui_manager_->Init();
  cursor_manager_ = std::make_unique<CursorManager>();
}

void Engine::InitApplication() {
  LOG_INFO("Initializing app...");
  application_ = CreateApp();
  application_->Init();
}

void Engine::InitializeVfs() {
  namespace fs = std::filesystem;
  vfs_ = std::make_shared<VirtualFileSystem>();

  // Mount physical directories (dev mode)
  auto mount_dir = [](const std::string& prefix, const fs::path& path,
                      int priority) {
    if (!path.empty() && fs::exists(path) && fs::is_directory(path)) {
      vfs_->Mount(prefix, path, priority);
    }
  };

  mount_dir("engine://", properties_.engine_assets_path, 100);
  if (properties_.editor_enabled) {
    mount_dir("editor://", properties_.editor_assets_path, 90);
  }
  mount_dir("app://", properties_.app_assets_path, 80);
  // user:// is the game's own directory, mounted once the game is known.

  // Scan executable directory for .wpak files (release mode bootstrap)
  fs::path exe_dir = urkern::GetExecutableDirectory();
  if (fs::exists(exe_dir)) {
    std::vector<fs::path> wpak_files;
    for (const auto& entry : fs::directory_iterator(exe_dir)) {
      if (entry.is_regular_file() && entry.path().extension() == ".wpak" &&
          Wpak::IsWpakFile(entry.path())) {
        wpak_files.push_back(entry.path());
      }
    }
    std::sort(wpak_files.begin(), wpak_files.end());
    for (size_t i = 0; i < wpak_files.size(); i++) {
      int priority = 60 - static_cast<int>(i);
      try {
        vfs_->MountPak(wpak_files[i], priority);
        LOG_INFO("Mounted wpak: {}", wpak_files[i].filename().string());
      } catch (const std::exception& e) {
        LOG_ERROR("Failed to mount wpak {}: {}",
                  wpak_files[i].filename().string(), e.what());
      }
    }
  }
}

void Engine::RegisterPrimitives() {
  asset_manager_->RegisterAndStore<Model>(kPrimitiveCube, "Cube", AssetType::Model, "engine://models/cube.obj",
      Primitives::CreateCube());
  vfs_->RegisterVirtualEntry("engine://models/cube.obj");
  asset_manager_->RegisterAndStore<Model>(
      kPrimitiveSphere, "Sphere", AssetType::Model, "engine://models/sphere.obj", Primitives::CreateSphere());
  vfs_->RegisterVirtualEntry("engine://models/sphere.obj");
  asset_manager_->RegisterAndStore<Model>(
      kPrimitivePlane, "Plane", AssetType::Model, "engine://models/plane.obj",
      Primitives::CreatePlane());
  vfs_->RegisterVirtualEntry("engine://models/plane.obj");
  asset_manager_->RegisterAndStore<Model>(
      kPrimitiveCylinder, "Cylinder", AssetType::Model,
      "engine://models/cylinder.obj", Primitives::CreateCylinder());
  vfs_->RegisterVirtualEntry("engine://models/cylinder.obj");
  asset_manager_->RegisterAndStore<Model>(
      kPrimitiveCapsule, "Capsule", AssetType::Model,
      "engine://models/capsule.obj", Primitives::CreateCapsule());
  vfs_->RegisterVirtualEntry("engine://models/capsule.obj");

  primitive_cube_ = kPrimitiveCube;
  primitive_sphere_ = kPrimitiveSphere;
  primitive_plane_ = kPrimitivePlane;
  primitive_cylinder_ = kPrimitiveCylinder;
  primitive_capsule_ = kPrimitiveCapsule;

  LOG_INFO("Registered {} primitive shapes", 5);
}

AssetHandle Engine::GetPrimitive(const std::string& name) {
  if (name == "Cube") {
    return primitive_cube_;
  }
  if (name == "Sphere") {
    return primitive_sphere_;
  }
  if (name == "Plane") {
    return primitive_plane_;
  }
  if (name == "Cylinder") {
    return primitive_cylinder_;
  }
  if (name == "Capsule") {
    return primitive_capsule_;
  }
  return {};
}

void Engine::BroadcastEvent(Event& event) {
  if (application_) {
    application_->OnEvent(event);
  }
}

void Engine::CleanupAssets() {
  asset_manager_->WaitForAsyncLoads();
  // They hold textures, which have to go before the device does.
  FontCache::Clear();
  asset_manager_->Clear();
  asset_manager_ = nullptr;
}

void Engine::CleanupRenderer() {
  cursor_manager_ = nullptr;
  ui_manager_ = nullptr;
  // Null in headless, where the renderer was never created.
  if (renderer_) {
    renderer_->Cleanup();
    renderer_ = nullptr;
  }
}

void Engine::CleanupWindow() {
  window_ = nullptr;
  dialogs::Destroy();
}

void Engine::CleanupEngine() {
  // Before the scripting runtime goes away, since our handler chains into the
  // one Mono installed and that stops being a sensible thing to call once Mono
  // has shut down.
  CrashHandler::Uninstall();

  // Shut down thread pool first (waits for pending tasks)
  thread_pool_ = nullptr;
  discord_rpc_ = nullptr;
  replication_manager_ = nullptr;
  network_scene_manager_ = nullptr;
  // before the network manager shuts znet down
  if (matchmaking_manager_) {
    // Whoever quits on purpose does not come back into the match.
    matchmaking_manager_->Disconnect();
    matchmaking_manager_ = nullptr;
  }
  if (network_manager_) {
    network_manager_->Shutdown();
    network_manager_ = nullptr;
  }
  scene_manager_ = nullptr;
  game_info_ = nullptr;
  script_manager_ = nullptr;
  behavior_registry_ = nullptr;
  if (audio_manager_) {
    audio_manager_->Shutdown();
    audio_manager_ = nullptr;
  }
  if (game_config_) {
    game_config_->Save();
    game_config_ = nullptr;
  }
  input_manager_ = nullptr;

  // Last, so anything shutting down above still reaches the file. A clean
  // exit ends with this line; its absence in a log is itself the signal that
  // the process died rather than quit.
  LOG_INFO("Engine shut down cleanly");
  Logger::CloseFile();
}

void Engine::CleanupApplication() {
  LOG_INFO("Cleaning up application...");
  // A loader on a worker thread hands its last step to the application's
  // main thread queue. Let the loads in flight finish while there still is
  // an application to hand it to.
  // TOCHECK: run headless only. Close the window in the middle of a load.
  if (asset_manager_) {
    asset_manager_->WaitForAsyncLoads();
  }
  delete application_;
  application_ = nullptr;
}

void Engine::InitGameConfig(const std::string& game_name) {
  if (game_config_) {
    game_config_->Save();
  }
  game_config_ = std::make_unique<UserConfig>(urkern::GetUserDataDirectory(game_name),
                                              "game_config.json");
  game_config_->Load();
}

const GameSource& Engine::game_source() {
  return game_info_ && game_info_->source != GameSource{}
             ? game_info_->source
             : script_manager_->game_source();
}

bool Engine::IsGuest() {
  if (network_manager_ && network_manager_->role() == NetworkRole::kClient) {
    return true;
  }
  const MatchInfo* match =
      matchmaking_manager_ ? matchmaking_manager_->match() : nullptr;
  return match != nullptr && match->host != matchmaking_manager_->player();
}

void Engine::SetGameInfo(std::shared_ptr<GameInfo> info) {
  game_info_ = std::move(info);
  developer_tools_ =
      game_info_ ? game_info_->developer_tools : DeveloperToolsSettings{};
  if (audio_manager_ && game_info_) {
    const PlatformProfile profile =
        game_info_->FindPlatform(game_info_->platform);
    audio_manager_->SetClipMemory(size_t{profile.sound_memory_mb} << 20,
                                  profile.compact_sounds);
  }
  if (!vfs_ || !game_info_) {
    return;
  }
  // Named after the game alone, so the editor and a built game share it.
  // TOCHECK: run from the runtime only. The editor calls this when it opens
  // or creates a project; check a save written in one shows up in the other.
  vfs_->Unmount(VirtualFileSystem::kUserMount);
  try {
    std::filesystem::path directory = properties_.game_data_path;
    if (directory.empty()) {
      directory =
          urkern::GetUserDataDirectory(game_info_->DataDirectoryName()) /
          "user";
    }
    std::filesystem::create_directories(directory);
    vfs_->Mount(VirtualFileSystem::kUserMount, directory);
    LOG_INFO("Game data directory: {}", directory.string());
  } catch (const std::exception& e) {
    LOG_WARN("No writable game data directory, saving will fail: {}", e.what());
  }
}

}  // namespace wiesel
