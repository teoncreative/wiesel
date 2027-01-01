
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#pragma once

#include "rendering/w_renderer.h"
#include <urkern/thread_pool.h>
#include "debug/w_frame_profiler.h"
#include "util/w_vfs.h"
#include "w_application.h"

namespace wiesel {

static constexpr const char* kEngineVersion = "2026.4.1";

class Scene;
class AssetManager;
class ScriptManager;
class SceneManager;
class UIManager;
class CursorManager;
class NativeBehaviorRegistry;
class AudioManager;
class MatchmakingManager;
class NetworkManager;
class NetworkSceneManager;
class ReplicationManager;
class UserConfig;
class InputManager;
struct DeveloperToolsSettings;
struct GameInfo;
struct GameSource;
class DiscordRPC;

struct EngineProperties {
  bool editor_enabled = false;
  bool enable_stdio = false;
  std::filesystem::path engine_assets_path;
  std::filesystem::path editor_assets_path;
  std::filesystem::path app_assets_path;
  std::filesystem::path project_path;    // editor-only: .wiesel file
  std::filesystem::path game_info_path;  // runtime: gameinfo.wgame file
  std::filesystem::path user_data_path;

  // Where the game's user:// files go instead of the per-user default. A
  // test run sets this to keep its saves apart from the player's.
  std::filesystem::path game_data_path;

  // Run with no window and no renderer, for automated tests and servers.
  // Scripts, physics, audio and networking all still run.
  bool headless = false;

  // Runtime. Bake every asset of the game and quit, without a window.
  bool bake = false;

  // Runtime. Export the game into this folder and quit, without a window.
  // With the runtime from another folder than this program's, see ExportGame.
  std::filesystem::path export_path;
  std::filesystem::path export_runtime_path;
  bool export_plain_scripts = false;
  bool export_dev_tools = false;
  std::string export_platform;  // see GameExportOptions::platform

  // Whether this is a game somebody exported, which has its gameinfo.wgame
  // next to the executable.
  bool is_exported = false;

  // An app for phones given to testers. They can reach its files, and it looks
  // closer at what the GPU does.
  bool is_test_app = false;

  // Runtime. Commands of the console to run before the game starts.
  std::vector<std::string> commands;

  // Headless only. Quit after this many frames; zero runs until something
  // calls Application::Close(). A test harness sets this so a hang shows up
  // as a wrong result rather than as a job that never returns.
  uint64_t max_frames = 0;

  // Feed this delta to every frame instead of the wall clock. This is what
  // makes a run reproducible: identical input produces an identical sequence
  // of physics steps, which wall-clock timing cannot promise. Zero keeps
  // wall-clock timing.
  float fixed_delta = 0.0f;

  // Write what the game sounds like to this wav file instead of playing it.
  // Every frame adds as much as its delta. The only way to get sound out of a
  // headless run.
  std::filesystem::path record_audio_path;

  // Next to the executable of an exported game.
  static constexpr const char* kExportedGameInfo = "gameinfo.wgame";
  // The folder for logs and settings, inside the per-user one.
  static constexpr const char* kUserDataName = "Wiesel";

  // From the command line and the environment, for the editor and
  // wiesel-runtime.
  static EngineProperties Parse(int argc, char** argv);
  // For a game that takes neither.
  static EngineProperties OfExportedGame();
};

class Engine {
 public:
  static void InitEngine(const EngineProperties& props);
  static void InitWindow(const WindowProperties&& props);
  static void InitRenderer(const RendererProperties&& props);
  static void InitApplication();

  static void CleanupAssets();
  static void CleanupRenderer();
  static void CleanupWindow();
  static void CleanupEngine();
  static void CleanupApplication();

  WIESEL_GETTER_FN static std::shared_ptr<Renderer> renderer() {
    return renderer_;
  }

  WIESEL_GETTER_FN static std::shared_ptr<AppWindow> window() {
    return window_;
  }

  WIESEL_GETTER_FN static std::shared_ptr<VirtualFileSystem> vfs() {
    return vfs_;
  }

  WIESEL_GETTER_FN static Application& app() { return *application_; }

  WIESEL_GETTER_FN static InputManager& input() { return *input_manager_; }

  WIESEL_GETTER_FN static AssetManager& asset_manager() {
    return *asset_manager_;
  }

  // True once InitEngine has built the asset system. A test harness drives
  // scenes and physics directly without ever calling it, so code that only
  // wants to register an asset dependency can ask instead of dereferencing a
  // null unique_ptr.
  WIESEL_GETTER_FN static bool has_asset_manager() {
    return asset_manager_ != nullptr;
  }

  WIESEL_GETTER_FN static ScriptManager& script_manager() {
    return *script_manager_;
  }

  WIESEL_GETTER_FN static NativeBehaviorRegistry& behavior_registry() {
    return *behavior_registry_;
  }

  WIESEL_GETTER_FN static urkern::ThreadPool& thread_pool() { return *thread_pool_; }

  WIESEL_GETTER_FN static AudioManager& audio() { return *audio_manager_; }

  WIESEL_GETTER_FN static NetworkManager& network() {
    return *network_manager_;
  }

  WIESEL_GETTER_FN static MatchmakingManager& matchmaking() {
    return *matchmaking_manager_;
  }

  WIESEL_GETTER_FN static NetworkSceneManager& network_scene_manager() {
    return *network_scene_manager_;
  }

  WIESEL_GETTER_FN static ReplicationManager& replication_manager() {
    return *replication_manager_;
  }

  WIESEL_GETTER_FN static SceneManager& scene_manager() {
    return *scene_manager_;
  }

  WIESEL_GETTER_FN static UIManager& ui_manager() { return *ui_manager_; }

  // False in a headless run, which has no window to show a cursor in.
  WIESEL_GETTER_FN static bool has_cursor_manager() {
    return cursor_manager_ != nullptr;
  }

  WIESEL_GETTER_FN static CursorManager& cursor_manager() {
    return *cursor_manager_;
  }

  // What may be opened over the game now. Starts with the settings of the
  // game, and scripts can change it.
  WIESEL_GETTER_FN static DeveloperToolsSettings& developer_tools() {
    return developer_tools_;
  }

  // Where the time of the frames goes. Off until somebody wants to know.
  WIESEL_GETTER_FN static FrameProfiler& profiler() { return profiler_; }

  WIESEL_GETTER_FN static std::shared_ptr<GameInfo> game_info() {
    return game_info_;
  }

  // Which state of its files the game is: from its export, or else when its
  // scripts were compiled.
  static const GameSource& game_source();

  // Also mounts the game's writable directory at user://.
  static void SetGameInfo(std::shared_ptr<GameInfo> info);

  // Returns nullptr if no game is loaded yet.
  WIESEL_GETTER_FN static UserConfig* game_config() {
    return game_config_.get();
  }

  static void InitGameConfig(const std::string& game_name);

  WIESEL_GETTER_FN static DiscordRPC& discord_rpc() { return *discord_rpc_; }
  WIESEL_GETTER_FN static const EngineProperties& properties() {
    return properties_;
  }

  static void BroadcastEvent(Event& event);

  // Whether somebody else hosts the game that is played right now: a server
  // this one is connected to, or another player of the match.
  static bool IsGuest();

 private:

  static void InitializeVfs();
  static void RegisterPrimitives();

  // Built-in primitive model handles
  static AssetHandle primitive_cube_;
  static AssetHandle primitive_sphere_;
  static AssetHandle primitive_plane_;
  static AssetHandle primitive_cylinder_;
  static AssetHandle primitive_capsule_;

 public:
  static AssetHandle GetPrimitive(const std::string& name);

 private:
  static EngineProperties properties_;
  static std::shared_ptr<Renderer> renderer_;
  static std::shared_ptr<AppWindow> window_;
  static std::shared_ptr<VirtualFileSystem> vfs_;
  static std::unique_ptr<InputManager> input_manager_;
  static std::unique_ptr<AssetManager> asset_manager_;

  static std::unique_ptr<ScriptManager> script_manager_;
  static std::unique_ptr<NativeBehaviorRegistry> behavior_registry_;
  static std::unique_ptr<urkern::ThreadPool> thread_pool_;
  static std::unique_ptr<AudioManager> audio_manager_;
  static std::unique_ptr<NetworkManager> network_manager_;
  static std::unique_ptr<MatchmakingManager> matchmaking_manager_;
  static std::unique_ptr<NetworkSceneManager> network_scene_manager_;
  static std::unique_ptr<ReplicationManager> replication_manager_;
  static std::unique_ptr<SceneManager> scene_manager_;
  static std::unique_ptr<UIManager> ui_manager_;
  static std::unique_ptr<CursorManager> cursor_manager_;
  static DeveloperToolsSettings developer_tools_;
  static FrameProfiler profiler_;
  static std::shared_ptr<GameInfo> game_info_;
  static std::unique_ptr<UserConfig> game_config_;
  static Application* application_;
  static std::unique_ptr<DiscordRPC> discord_rpc_;
};

Application* CreateApp();
}  // namespace wiesel