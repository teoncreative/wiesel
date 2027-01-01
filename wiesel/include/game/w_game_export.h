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

#include <expected>
#include <filesystem>
#include <string>

#include "game/w_asset_export.h"
#include "game/w_game_info.h"

namespace wiesel {

struct GameExportOptions {
  // The folder the runtime was built into or an unpacked editor bundle, also
  // for another system than this one. A bundle brings the assets and scripts of
  // the engine it was built with, so they fit its executable.
  std::filesystem::path runtime_dir;
  // The scripts go in as machine code without names or texts, see
  // w_script_protection.h. A file next to the export tells the names.
  bool protect_scripts = true;
  // For tests of an exported game: wiesel-runtime with its options and
  // debuggers instead of wiesel-player, which has none in it.
  bool dev_tools = false;
  // The kind of device it is for, see PlatformProfile. Empty for computers.
  // For a mobile one it is no program yet but what runtime/ios.cmake makes an
  // app of, with the scripts as they are compiled.
  std::string platform;
};

// Makes a game that runs on its own out of the mounted one, in `export_dir`.
// Returns what went wrong otherwise.
std::expected<AssetExportSummary, std::string> ExportGame(
    const GameInfo& info, const std::filesystem::path& export_dir,
    const GameExportOptions& options);

// The folder of the runtime that belongs to this program. Empty without one.
std::filesystem::path FindRuntimeDirectory();

}  // namespace wiesel
