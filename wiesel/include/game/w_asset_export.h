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

#include "asset/w_asset_baker.h"
#include "game/w_platform_profile.h"

namespace wiesel {

struct AssetExportSummary {
  BakeSummary bake;
  size_t files = 0;       // in the archives
  size_t left_out = 0;    // sources the game does not need
  size_t reduced = 0;     // assets made smaller for the platform
  uint64_t bytes = 0;     // size of all archives

  std::string Describe() const;
};

// Packs the assets of the mounted game and the ones of the engine into
// archives in `export_dir`, in place of the archives there. Textures and
// models go in as they are baked, without the files they were made from, and
// smaller if the profile asks for it. The assets of the engine can be left out
// for a game that gets them elsewhere. Returns what went wrong otherwise.
std::expected<AssetExportSummary, std::string> ExportAssets(
    const std::filesystem::path& export_dir, bool with_engine = true,
    const PlatformProfile& profile = {});

}  // namespace wiesel
