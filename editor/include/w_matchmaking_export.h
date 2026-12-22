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

#include <filesystem>
#include <string>

#include "networking/w_matchmaking_settings.h"

namespace wiesel::editor {

// The zmustr sources that come with the editor, empty without them.
std::filesystem::path FindZmustr();

// Writes a server for the game into a folder: everything that is needed to run
// it with Docker, instructions included. Over an older one it only replaces what
// an export brings, not what the server made there.
bool ExportMatchmakingServer(const MatchmakingSettings& config,
                             const std::filesystem::path& zmustr,
                             const std::filesystem::path& folder,
                             std::string& error);

}  // namespace wiesel::editor
