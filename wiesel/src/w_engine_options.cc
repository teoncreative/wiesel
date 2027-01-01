//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

// A file of its own, so that a program that does not parse options, such as an
// exported game, is linked without any of them.

#include <urkern/platform.h>

#include <cxxopts.hpp>
#include <iostream>

#include "w_engine.h"

namespace wiesel {

EngineProperties EngineProperties::Parse(int argc, char** argv) {
  EngineProperties config;
  std::filesystem::path exe_dir = urkern::GetExecutableDirectory();

  // Setup cxxopts
  cxxopts::Options options(argv[0], "Wiesel Game Engine");

  options.add_options()("e,editor", "Enable editor layer",
                        cxxopts::value<bool>()->default_value("false"))(
      "engine-assets", "Path to engine assets directory or pak file",
      cxxopts::value<std::string>())(
      "editor-assets", "Path to editor assets directory or pak file",
      cxxopts::value<std::string>())("app-assets",
                                     "Path to application assets directory",
                                     cxxopts::value<std::string>())(
      "project", "Path to project file (editor)",
      cxxopts::value<std::string>())("game-info", "Path to gameinfo.wgame file",
                                     cxxopts::value<std::string>())(
      "game-data",
      "Directory for the game's user:// files, instead of the per-user one",
      cxxopts::value<std::string>())(
      "enable-stdio", "Keep console window visible (runtime)",
      cxxopts::value<bool>()->default_value("false"))(
      "headless", "Run with no window or renderer",
      cxxopts::value<bool>()->default_value("false"))(
      "frames", "Headless: quit after N frames (0 = run until closed)",
      cxxopts::value<uint64_t>()->default_value("0"))(
      "bake", "Bake every asset of the game and quit (runtime)",
      cxxopts::value<bool>()->default_value("false"))(
      "export", "Export the game into this folder and quit (runtime)",
      cxxopts::value<std::string>())(
      "export-runtime",
      "Folder with the wiesel-player to export the game with, such as an "
      "unpacked editor bundle for another system",
      cxxopts::value<std::string>())(
      "export-platform",
      "Export for this kind of device, 'mobile' for phones and tablets, with "
      "assets that take less memory",
      cxxopts::value<std::string>()->default_value(""))(
      "export-plain-scripts",
      "Export the scripts as they are compiled, which anybody can read",
      cxxopts::value<bool>()->default_value("false"))(
      "export-dev-tools",
      "Export with wiesel-runtime, for tests: with these options and the "
      "debuggers",
      cxxopts::value<bool>()->default_value("false"))(
      "fixed-delta",
      "Seconds per frame instead of wall clock, for reproducible runs "
      "(0 = wall clock)",
      cxxopts::value<float>()->default_value("0"))(
      "exec",
      "Command of the console to run before the game starts, can be given "
      "several times",
      cxxopts::value<std::vector<std::string>>())(
      "record-audio",
      "Write the sound to a wav file instead of playing it",
      cxxopts::value<std::string>())("h,help",
                                                   "Print usage information");

  try {
    auto result = options.parse(argc, argv);

    // Handle help
    if (result.count("help")) {
      std::cout << options.help() << std::endl;
      std::exit(0);
    }

    // Parse flags
    config.editor_enabled = result["editor"].as<bool>();
    config.enable_stdio = result["enable-stdio"].as<bool>();
    config.bake = result["bake"].as<bool>();
    config.headless = result["headless"].as<bool>() || config.bake ||
                      result.count("export") > 0;
    config.max_frames = result["frames"].as<uint64_t>();
    config.fixed_delta = result["fixed-delta"].as<float>();

    // Parse optional paths
    if (result.count("engine-assets")) {
      config.engine_assets_path = result["engine-assets"].as<std::string>();
    }

    if (result.count("editor-assets")) {
      config.editor_assets_path = result["editor-assets"].as<std::string>();
    }

    if (result.count("app-assets")) {
      config.app_assets_path = result["app-assets"].as<std::string>();
    }

    if (result.count("project")) {
      config.project_path = result["project"].as<std::string>();
    }

    if (result.count("game-info")) {
      config.game_info_path = result["game-info"].as<std::string>();
    }

    if (result.count("game-data")) {
      config.game_data_path = result["game-data"].as<std::string>();
    }

    if (result.count("export")) {
      config.export_path = result["export"].as<std::string>();
    }

    config.export_plain_scripts = result["export-plain-scripts"].as<bool>();
    config.export_dev_tools = result["export-dev-tools"].as<bool>();
    config.export_platform = result["export-platform"].as<std::string>();
    if (result.count("export-runtime")) {
      config.export_runtime_path = result["export-runtime"].as<std::string>();
    }

    if (result.count("exec")) {
      config.commands = result["exec"].as<std::vector<std::string>>();
    }

    if (result.count("record-audio")) {
      config.record_audio_path = result["record-audio"].as<std::string>();
    }

  } catch (const cxxopts::exceptions::exception& e) {
    std::cerr << "Error parsing arguments: " << e.what() << std::endl;
    std::cerr << options.help() << std::endl;
    std::exit(1);
  }

  // Fallback to environment variables
  if (config.engine_assets_path.empty()) {
    if (const char* env = std::getenv("WIESEL_ENGINE_ASSETS")) {
      config.engine_assets_path = env;
    }
  }

  if (config.editor_assets_path.empty() && config.editor_enabled) {
    if (const char* env = std::getenv("WIESEL_EDITOR_ASSETS")) {
      config.editor_assets_path = env;
    }
  }

  if (config.app_assets_path.empty()) {
    if (const char* env = std::getenv("WIESEL_APP_ASSETS")) {
      config.app_assets_path = env;
    }
  }

  if (config.project_path.empty()) {
    if (const char* env = std::getenv("WIESEL_PROJECT_PATH")) {
      config.project_path = env;
    }
  }

  if (config.game_info_path.empty()) {
    if (const char* env = std::getenv("WIESEL_GAME_INFO")) {
      config.game_info_path = env;
    }
  }

  // Auto-discover gameinfo.wgame next to exe or in CWD
  std::filesystem::path exe_info = exe_dir / kExportedGameInfo;
  config.is_exported = std::filesystem::exists(exe_info);
  if (config.game_info_path.empty()) {
    std::filesystem::path cwd_info = "gameinfo.wgame";
    if (std::filesystem::exists(cwd_info)) {
      config.game_info_path = cwd_info;
    } else if (config.is_exported) {
      config.game_info_path = exe_info;
    }
  }

  // Final fallback to default locations
  if (config.engine_assets_path.empty()) {
    // Development: Look for source tree
    std::filesystem::path dev_path = exe_dir / "../../../engine/assets";
    if (std::filesystem::exists(dev_path)) {
      config.engine_assets_path = dev_path;
    } else {
      // Bundle: Look for engine/ directory next to executable
      std::filesystem::path bundle_path = exe_dir / "engine";
      if (std::filesystem::exists(bundle_path)) {
        config.engine_assets_path = bundle_path;
      }
    }
  }

  if (config.editor_assets_path.empty() && config.editor_enabled) {
    std::filesystem::path dev_path = exe_dir / "../../../editor/assets";
    if (std::filesystem::exists(dev_path)) {
      config.editor_assets_path = dev_path;
    } else {
      // Bundle: Look for editor/ directory next to executable
      std::filesystem::path bundle_path = exe_dir / "editor";
      if (std::filesystem::exists(bundle_path)) {
        config.editor_assets_path = bundle_path;
      }
    }
  }

  if (config.app_assets_path.empty()) {
    // Default to assets/ relative to current working directory
    std::filesystem::path default_app =
        std::filesystem::current_path() / "assets";
    if (std::filesystem::exists(default_app)) {
      config.app_assets_path = default_app;
    }
  }

  if (config.user_data_path.empty()) {
    config.user_data_path = urkern::GetUserDataDirectory(kUserDataName);
  }

  return config;
}

}  // namespace wiesel
