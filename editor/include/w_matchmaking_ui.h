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

#include "networking/w_matchmaking_settings.h"

namespace wiesel::editor {

// The Online page of Project Settings. Returns true when something changed.
bool RenderMatchmakingSettings(std::optional<MatchmakingSettings>& settings,
                               const std::string& game_name);

// Asks for a folder and writes the server into it.
void ExportMatchmakingServerDialog(const MatchmakingSettings& settings);

}  // namespace wiesel::editor
