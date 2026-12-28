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
#include <vector>

#include "asset/w_asset_handle.h"

namespace wiesel {

struct AssetCatalogEntry {
  std::string path;  // inside the assets directory: "audio/boss_roar_0.wav"
  AssetType type = AssetType::None;
  AssetHandle handle;
};

// C# source of the class `Assets`, through which scripts name assets without
// their paths: a nested class for every folder and a field for every asset a
// script has a type for, so the file above is `Assets.Audio.BossRoar0`. Two
// assets of a folder that would get the same name both get their type behind
// it.
std::string GenerateAssetCatalog(std::vector<AssetCatalogEntry> entries);

// Writes the catalog of the app's assets into `dir` and returns the file. It
// is only touched when something changed, so a build can skip it.
std::filesystem::path WriteAssetCatalog(const std::filesystem::path& dir);

}  // namespace wiesel
