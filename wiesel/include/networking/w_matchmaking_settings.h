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

#include <nlohmann/json.hpp>

#include "w_pch.h"

namespace wiesel {

// Where a game finds its zmustr service, and what it wants from it. Part of
// gameinfo.wgame, in the same form the service reads, so an export only has to
// write it down. It ships with the game, so nothing in it is a secret.
struct MatchmakingSettings {
  // To start from: one queue for two players.
  static MatchmakingSettings Create(const std::string& game_name);

  // https://mm.irrl.dev
  WIESEL_GETTER_FN std::string endpoint() const;
  // The game's id at the service, and the name of its file there.
  WIESEL_GETTER_FN std::string game() const;
  // The host in the endpoint, empty when that is not a web address.
  WIESEL_GETTER_FN std::string domain() const;

  // What keeps it from working, in words. The service checks the rest, see
  // `zmustr check`.
  std::vector<std::string> Check() const;

  // Whatever is not known here is kept as it is.
  nlohmann::json rules = nlohmann::json::object();
};

}  // namespace wiesel
