//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "game/w_asset_export.h"

#include <set>

#include "asset/w_asset_manager.h"
#include "asset/w_model_loader.h"
#include "asset/w_texture_loader.h"
#include "rendering/w_skybox.h"
#include "util/w_vfs.h"
#include "w_engine.h"

namespace wiesel {

namespace {

namespace fs = std::filesystem;

constexpr const char* kAppMount = "app://";
constexpr const char* kEngineMount = "engine://";

// What was baked for the game, and the files that makes unnecessary.
struct BakedAssets {
  std::vector<Wpak::PackEntry> files;
  std::set<std::string> sources;
};

BakedAssets CollectBaked(bool with_engine) {
  BakedAssets baked;
  const AssetManager& manager = Engine::asset_manager();
  const std::set<std::string> skies = FindSkyPictures();
  for (AssetType type : {AssetType::Model, AssetType::Texture}) {
    for (const AssetHandle& handle : manager.GetAllOfType(type)) {
      const AssetMetadata* meta = manager.GetMetadata(handle);
      if (skies.contains(meta->virtual_source_path) ||
          (!with_engine &&
           meta->virtual_source_path.starts_with(kEngineMount))) {
        continue;
      }
      const std::optional<BakeKey> key = type == AssetType::Model
                                             ? ModelBakeKey(*meta)
                                             : TextureBakeKey(*meta);
      std::optional<std::vector<std::string>> sources =
          key ? BakeCache::FreshSources(handle, *key) : std::nullopt;
      const std::optional<fs::path> file = BakeCache::PhysicalPathOf(handle);
      if (!sources || !file) {
        continue;
      }
      baked.files.push_back({file->filename().string(), *file,
                             static_cast<uint64_t>(fs::file_size(*file))});
      // The files of a texture inside a model are the ones of the model.
      if (meta->virtual_source_path.find('#') == std::string::npos) {
        baked.sources.insert(sources->begin(), sources->end());
      }
    }
  }
  // The light of a sky. Its pictures are still needed for the sky itself.
  for (const AssetHandle& handle : manager.GetAllOfType(AssetType::Skybox)) {
    const std::optional<fs::path> file = BakeCache::PhysicalPathOf(handle);
    if (file && IsSkyLightBaked(handle) &&
        (with_engine || !manager.GetMetadata(handle)
                             ->virtual_source_path.starts_with(kEngineMount))) {
      baked.files.push_back({file->filename().string(), *file,
                             static_cast<uint64_t>(fs::file_size(*file))});
    }
  }
  return baked;
}

// Scripts ship compiled, and these folders hold what the build left behind.
bool IsLeftOut(const fs::path& relative) {
  static const std::set<std::string> kFolders = {"obj", "bin", "out"};
  static const std::set<std::string> kExtensions = {".cs", ".csproj", ".sln",
                                                    ".pdb", ".mdb"};
  return kFolders.contains(relative.begin()->string()) ||
         kExtensions.contains(relative.extension().string());
}

// Only the ones an export makes, "pak_01.wpak". All of them get mounted, so
// none may stay from an export before.
void RemoveOldArchives(const fs::path& dir) {
  std::vector<fs::path> old;
  for (const fs::directory_entry& entry : fs::directory_iterator(dir)) {
    const std::string name = entry.path().filename().string();
    if (name.starts_with("pak_") && name.ends_with(".wpak") &&
        Wpak::IsWpakFile(entry.path())) {
      old.push_back(entry.path());
    }
  }
  for (const fs::path& path : old) {
    fs::remove(path);
  }
}

}  // namespace

std::string AssetExportSummary::Describe() const {
  return std::format(
      "{} files, {:.1f} MB, {} sources left out, {} assets could not be baked",
      files, static_cast<double>(bytes) / 1e6, left_out, bake.failed);
}

std::expected<AssetExportSummary, std::string> ExportAssets(
    const fs::path& export_dir, bool with_engine) {
  AssetExportSummary summary;
  summary.bake = BakeAllAssets();
  const BakedAssets baked = CollectBaked(with_engine);

  std::error_code error;
  fs::create_directories(export_dir, error);
  if (error) {
    return std::unexpected("There is no writing to " + export_dir.string());
  }
  RemoveOldArchives(export_dir);

  int next_archive = 1;
  auto pack = [&](const std::vector<Wpak::PackEntry>& files,
                  const std::string& mount) -> std::optional<std::string> {
    if (files.empty()) {
      return std::nullopt;
    }
    auto archives = Wpak::WriteArchive(export_dir, files, mount, next_archive);
    if (!archives) {
      return "Could not pack " + mount + ": " +
             Wpak::ErrorToString(archives.error());
    }
    next_archive += static_cast<int>(archives->size());
    summary.files += files.size();
    for (const fs::path& archive : *archives) {
      summary.bytes += fs::file_size(archive);
    }
    return std::nullopt;
  };

  std::vector<std::string> mounts = {kAppMount};
  if (with_engine) {
    mounts.push_back(kEngineMount);
  }
  for (const std::string& mount : mounts) {
    const std::optional<fs::path> folder =
        Engine::vfs()->GetPhysicalPath(mount);
    if (!folder) {
      return std::unexpected("There is no folder behind " + mount);
    }
    auto files = Wpak::CollectFiles(*folder);
    if (!files) {
      return std::unexpected("Could not read " + folder->string() + ": " +
                             Wpak::ErrorToString(files.error()));
    }
    const bool is_app = mount == kAppMount;
    summary.left_out += std::erase_if(*files, [&](const Wpak::PackEntry& file) {
      return (is_app && IsLeftOut(file.relative_path)) ||
             baked.sources.contains(mount + file.relative_path);
    });
    if (std::optional<std::string> problem = pack(*files, mount)) {
      return std::unexpected(*problem);
    }
  }
  if (std::optional<std::string> problem =
          pack(baked.files, BakeCache::kMount)) {
    return std::unexpected(*problem);
  }
  return summary;
}

}  // namespace wiesel
