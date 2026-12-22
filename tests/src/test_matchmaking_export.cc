//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include <cstdlib>
#include <fstream>

#include "game/w_game_info.h"
#include "networking/w_matchmaking_settings.h"
#include "w_matchmaking_export.h"
#include "w_test.h"

using namespace wiesel;
namespace fs = std::filesystem;

namespace {

std::string Read(const fs::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), {}};
}

void Write(const fs::path& path, const std::string& text) {
  fs::create_directories(path.parent_path());
  std::ofstream(path, std::ios::binary) << text;
}

bool Contains(const std::string& text, const std::string& part) {
  return text.find(part) != std::string::npos;
}

}  // namespace

WIESEL_TEST(MatchmakingSettingsAreChecked) {
  auto config = MatchmakingSettings::Create("Grid Fall 2: The Return!");
  EXPECT_TRUE(config.game() == "grid-fall-2-the-return");
  EXPECT_TRUE(config.Check().empty());
  config.rules["endpoint"] = "https://mm.example.org:8443/x";
  EXPECT_TRUE(config.domain() == "mm.example.org" && config.Check().empty());

  auto broken = [&](const char* path, nlohmann::json value) {
    auto copy = config;
    copy.rules[nlohmann::json::json_pointer(path)] = std::move(value);
    return copy.Check().size() == 1;
  };
  EXPECT_TRUE(broken("/endpoint", "mm.example.org"));
  EXPECT_TRUE(broken("/endpoint", "http://mm.example.org"));
  EXPECT_TRUE(broken("/endpoint", 3));
  EXPECT_TRUE(broken("/game", "Grid Fall"));
  EXPECT_TRUE(broken("/queues/Big One", {{"players", {2, 2}}}));
  EXPECT_TRUE(broken("/queues/duo/players", {3, 2}));
  EXPECT_TRUE(broken("/queues/duo/players", {1, 1}));
  EXPECT_TRUE(broken("/queues/duo/players", 2));
  EXPECT_TRUE(broken("/queues/duo", "x"));
}

WIESEL_TEST(MatchmakingSettingsAreSavedWithTheGame) {
  fs::path path = fs::temp_directory_path() / "wiesel_mm_info.wgame";
  GameInfo info;
  EXPECT_TRUE(info.Save(path) && !GameInfo::Load(path)->matchmaking);
  info.matchmaking = MatchmakingSettings::Create("gridfall");
  info.matchmaking->rules["later"] = "kept";
  EXPECT_TRUE(info.Save(path));
  auto loaded = GameInfo::Load(path);
  EXPECT_TRUE(loaded->matchmaking &&
              loaded->matchmaking->rules == info.matchmaking->rules);
  fs::remove(path);
}

WIESEL_TEST(MatchmakingServerIsExported) {
  fs::path zmustr = editor::FindZmustr();
  if (zmustr.empty()) {
    return;  // without the submodule
  }
  fs::path folder = fs::temp_directory_path() / "wiesel_mm_export" / "server";
  fs::remove_all(folder.parent_path());
  auto config = MatchmakingSettings::Create("gridfall");
  config.rules["endpoint"] = "https://mm.example.org";
  config.rules["unknown to the editor"] = 7;
  std::string error;
  EXPECT_TRUE(editor::ExportMatchmakingServer(config, zmustr, folder, error));
  for (const char* name :
       {"docker-compose.yml", "Caddyfile", "service.toml", "README.md",
        "zmustr/Dockerfile", "zmustr/src/main.rs", "zmustr/Cargo.lock"}) {
    EXPECT_TRUE(fs::exists(folder / name));
  }
  EXPECT_TRUE((fs::status(folder / "start.sh").permissions() &
               fs::perms::owner_exec) != fs::perms::none);
  std::string settings = Read(folder / "settings.env");
  EXPECT_TRUE(Contains(settings, "\nDOMAIN=mm.example.org\n"));
  EXPECT_TRUE(Contains(settings, "\nZMUSTR_SOURCE=./zmustr\n"));
  EXPECT_TRUE(Contains(settings, "\nRELAY_PORT=5002\n"));
  EXPECT_TRUE(
      Contains(Read(folder / "README.md"), "https://mm.example.org/readyz"));
  EXPECT_TRUE(nlohmann::json::parse(Read(folder / "games/gridfall.json")) ==
              config.rules);

  // again, over a server that has been running
  Write(folder / "secrets.env", "ZMUSTR_KEYS=1:x");
  Write(folder / "local.env", "RELAY_PORT=6000");
  Write(folder / "games/other.json", "{}");
  Write(folder / "zmustr/src/old.rs", "gone");
  config.rules["endpoint"] = "https://mm.example.net";
  EXPECT_TRUE(editor::ExportMatchmakingServer(config, zmustr, folder, error));
  EXPECT_TRUE(Read(folder / "secrets.env") == "ZMUSTR_KEYS=1:x");
  EXPECT_TRUE(Read(folder / "local.env") == "RELAY_PORT=6000");
  EXPECT_TRUE(fs::exists(folder / "games/other.json"));
  EXPECT_TRUE(!fs::exists(folder / "zmustr/src/old.rs"));
  EXPECT_TRUE(Contains(Read(folder / "settings.env"), "DOMAIN=mm.example.net"));

  config.rules["game"] = "../escape";
  EXPECT_TRUE(!editor::ExportMatchmakingServer(config, zmustr, folder, error));
  EXPECT_TRUE(!error.empty());
  if (const char* keep = std::getenv("WIESEL_TEST_KEEP_EXPORT")) {
    config.rules["game"] = "gridfall";
    config.rules.erase("unknown to the editor");
    editor::ExportMatchmakingServer(config, zmustr, keep, error);
  }
  fs::remove_all(folder.parent_path());
}
