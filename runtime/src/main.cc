//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

// wiesel-runtime and wiesel-player are both made from this file. The first one
// has WIESEL_DEV_TOOLS, everything to test, bake and export a game. The second
// one is what games are shipped with: whatever is not called here is not
// linked into it either.

#include "game/w_game_application.h"
#include "game/w_game_info.h"
#include "layer/w_layerdevtools.h"
#include "layer/w_layerscene.h"
#include "util/w_command.h"
#include "util/w_discord_rpc.h"
#include "util/w_platform.h"
#include "w_engine.h"

#ifdef WIESEL_DEV_TOOLS
#include <urkern/platform.h>

#include "asset/w_asset_baker.h"
#include "game/w_game_export.h"
#include "layer/w_layeruidebugger.h"
#endif

#include <clocale>

#ifdef WIN32
#include <windows.h>
#endif

#ifdef WIESEL_PHONE
// Starts the app the way the phone wants it and calls main() from there
#include <SDL3/SDL_main.h>
#endif

using namespace wiesel;

class RuntimeApplication : public GameApplication {
 public:
  RuntimeApplication() : GameApplication({"Wiesel", {1280, 720}}, {}) {}

  ~RuntimeApplication() override = default;

  void Init() override {
    PushLayer(std::make_shared<SceneLayer>());
#ifdef WIESEL_DEV_TOOLS
    PushLayer(std::make_shared<UIDebuggerLayer>());
#endif
    PushLayer(std::make_shared<DeveloperToolsLayer>());

    const EngineProperties& props = Engine::properties();

    std::filesystem::path game_info_path = props.game_info_path;

    if (!std::filesystem::exists(game_info_path)) {
      LOG_ERROR(
          "No gameinfo.wgame found. It has to be next to the executable, or "
          "wiesel-runtime is told where with --game-info <path>.");
      return;
    }

    const bool loaded = LoadGame(game_info_path, props.app_assets_path);
    if (!loaded) {
      LOG_ERROR("Failed to load game from: {}", game_info_path.string());
    }
#ifdef WIESEL_DEV_TOOLS
    // Whatever the game says about those who play it.
    Engine::developer_tools() = {.console = true, .profiler = true};
    for (const std::string& command : props.commands) {
      DeveloperConsole::Get().Execute(command);
    }
    if (props.bake) {
      BakeAllAssets();
      Close();
    }
    if (!props.export_path.empty()) {
      Close(loaded && Export() ? 0 : 1);
    }
#endif
    // Tests, bakes and exports are nothing to show around.
    if (loaded && !props.headless && !props.bake && props.export_path.empty()) {
      Engine::discord_rpc().Connect(
          Engine::game_info()->discord_application_id,
          DiscordRPC::Owner::kGame);
    }
  }

#ifdef WIESEL_DEV_TOOLS
 private:
  static bool Export() {
    const EngineProperties& props = Engine::properties();
    const std::expected<AssetExportSummary, std::string> result = ExportGame(
        *Engine::game_info(), props.export_path,
        {.runtime_dir = props.export_runtime_path.empty()
                            ? FindRuntimeDirectory()
                            : props.export_runtime_path,
         .protect_scripts = !props.export_plain_scripts,
         .dev_tools = props.export_dev_tools,
         .platform = props.export_platform});
    if (!result) {
      LOG_ERROR("Export: {}", result.error());
      return false;
    }
    LOG_INFO("Exported the game to {}: {}", props.export_path.string(),
             result->Describe());
    return true;
  }
#endif
};

Application* wiesel::CreateApp() {
  return new RuntimeApplication();
}

static int RunEngine(int argc, char** argv) {
  std::setlocale(LC_ALL, "C");
#ifdef WIN32
  bool wants_stdio = false;
#ifdef WIESEL_DEV_TOOLS
  // Check if --enable-stdio is in args before parsing
  for (int i = 1; i < argc; i++) {
    if (std::string(argv[i]) == "--enable-stdio") {
      wants_stdio = true;
      break;
    }
  }
  if (wants_stdio) {
    urkern::AllocateConsole();
    urkern::EnableAnsiColors();
  }
#endif
  if (!wants_stdio) {
    // Redirect stdout/stderr to NUL immediately so LOG_* calls don't crash
    FILE* f = nullptr;
    freopen_s(&f, "NUL", "w", stdout);
    freopen_s(&f, "NUL", "w", stderr);
  }
#endif
  DeveloperConsole::Init();

#ifdef WIESEL_DEV_TOOLS
  RegisterEngineCommands(DeveloperConsole::Get());
  EngineProperties properties = EngineProperties::Parse(argc, argv);
#else
  EngineProperties properties = EngineProperties::OfExportedGame();
#endif
#ifdef WIESEL_TEST_APP
  // What the Files app shows of it, see WIESEL_APP_TEST in ios.cmake. The
  // messages of the system and MoltenVK go there as well.
  properties.is_test_app = true;
  properties.user_data_path =
      std::filesystem::path(std::getenv("HOME")) / "Documents";
  const std::filesystem::path system_log =
      properties.user_data_path / "system.log";
  Logger::KeepOldFiles(system_log);
  std::freopen(system_log.c_str(), "w", stderr);
  std::setvbuf(stderr, nullptr, _IONBF, 0);
#endif

  Engine::InitEngine(properties);
  Engine::InitApplication();
  Engine::app().Run();
#ifdef SDL_PLATFORM_IOS
  // It goes on without this function.
  return 0;
#endif
  const int exit_code = Engine::app().exit_code();
  Engine::CleanupApplication();
  Engine::CleanupAssets();
  Engine::CleanupWindow();
  Engine::CleanupEngine();
  Engine::CleanupRenderer();
  DeveloperConsole::Cleanup();
  return exit_code;
}

#ifdef WIN32
int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
  return RunEngine(__argc, __argv);
}
#else
int main(int argc, char** argv) {
  return RunEngine(argc, argv);
}
#endif