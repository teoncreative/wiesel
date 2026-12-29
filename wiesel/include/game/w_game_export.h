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

// Makes a game that runs on its own out of the mounted one, in `export_dir`.
// The executable and what it needs from the system come from `runtime_dir`,
// which is the folder wiesel-runtime was built into or an unpacked editor
// bundle. It may be for another system than this one. A bundle also brings the
// assets and scripts of the engine it was built with, so they fit its
// executable. The scripts of the game go in as machine code without names or
// texts unless `protect_scripts` is off, see w_script_protection.h; a file
// next to `export_dir` tells the names. Returns what went wrong otherwise.
std::expected<AssetExportSummary, std::string> ExportGame(
    const GameInfo& info, const std::filesystem::path& export_dir,
    const std::filesystem::path& runtime_dir, bool protect_scripts = true);

// The folder of the runtime that belongs to this program. Empty without one.
std::filesystem::path FindRuntimeDirectory();

}  // namespace wiesel
