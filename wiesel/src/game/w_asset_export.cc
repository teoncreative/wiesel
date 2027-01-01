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
#include "asset/w_asset_properties.h"
#include "asset/w_model_bake.h"
#include "asset/w_model_loader.h"
#include "asset/w_texture_loader.h"
#include "game/w_asset_reduction.h"
#include "rendering/w_mesh.h"
#include "rendering/w_skybox.h"
#include "rendering/w_texture_image.h"
#include "util/w_logger.h"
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

// Textures that documents or styles of the user interface name. They are seen
// up close and have to stay sharp.
std::set<std::string> FindInterfacePictures() {
  const AssetManager& manager = Engine::asset_manager();
  std::string text;
  for (AssetType type : {AssetType::UIDocument, AssetType::UIStylesheet}) {
    for (const AssetHandle& handle : manager.GetAllOfType(type)) {
      const VfsFile file = Engine::vfs()->Open(
          manager.GetMetadata(handle)->virtual_source_path);
      if (file) {
        text.append(reinterpret_cast<const char*>(file.Data()), file.Size());
      }
    }
  }
  std::set<std::string> pictures;
  for (const AssetHandle& handle : manager.GetAllOfType(AssetType::Texture)) {
    const std::string& path = manager.GetMetadata(handle)->virtual_source_path;
    if (text.contains(path.substr(path.rfind('/') + 1))) {
      pictures.insert(path);
    }
  }
  return pictures;
}

// Writes the smaller form of a baked asset to `file`. False when it stays as
// it is.
bool WriteReduced(const AssetMetadata& meta, const AssetHandle& handle,
                  const BakeKey& key, const PlatformProfile& profile,
                  const fs::path& file) {
  if (meta.type == AssetType::Model) {
    if (profile.model_error <= 0.0f) {
      return false;
    }
    const std::optional<std::vector<uint8_t>> data =
        BakeCache::Load(handle, key);
    const std::shared_ptr<Model> model = data ? ParseModel(*data) : nullptr;
    return model && ReduceModel(*model, profile.model_error) &&
           BakeCache::WriteCopy(handle, key, SerializeModel(*model), file);
  }
  const auto* set = meta.GetProperties<TextureAssetProperties>();
  const TextureAssetProperties properties =
      set ? *set : TextureAssetProperties();
  const auto own = properties.max_sizes.find(profile.name);
  const uint32_t max_size = own != properties.max_sizes.end()
                                ? own->second
                                : profile.max_texture_size;
  if (max_size == 0 || properties.asset_type == TextureAssetType::Sprite) {
    return false;
  }
  std::optional<TextureImage> image = LoadTextureImage(handle, false);
  return image && ReduceTexture(*image, max_size) &&
         BakeCache::WriteCopy(handle, key, image->Serialize(), file);
}

// Smaller files are written into `folder`.
BakedAssets CollectBaked(bool with_engine, const PlatformProfile& profile,
                         const fs::path& folder, size_t& reduced) {
  BakedAssets baked;
  const AssetManager& manager = Engine::asset_manager();
  const std::set<std::string> skies = FindSkyPictures();
  const std::set<std::string> sharp = FindInterfacePictures();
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
      std::optional<fs::path> file = BakeCache::PhysicalPathOf(handle);
      if (!sources || !file) {
        continue;
      }
      const fs::path smaller = folder / file->filename();
      if (!sharp.contains(meta->virtual_source_path) &&
          WriteReduced(*meta, handle, *key, profile, smaller)) {
        file = smaller;
        reduced++;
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

// Skies ship as pictures. The ones that are too large for the profile are
// written into `folder` and take the place of the files there.
void ReduceSkies(std::vector<Wpak::PackEntry>& files, const std::string& mount,
                 const std::set<std::string>& skies,
                 const PlatformProfile& profile, const fs::path& folder,
                 size_t& reduced) {
  for (Wpak::PackEntry& file : files) {
    const std::string path = mount + file.relative_path;
    if (profile.max_sky_size == 0 || !skies.contains(path)) {
      continue;
    }
    const std::optional<std::vector<uint8_t>> picture =
        ReduceSkyPicture(path, profile.max_sky_size);
    if (!picture) {
      continue;
    }
    const fs::path smaller =
        folder / std::format("sky_{}_{}", reduced,
                             fs::path(file.relative_path).filename().string());
    std::ofstream out(smaller, std::ios::binary);
    out.write(reinterpret_cast<const char*>(picture->data()),
              static_cast<std::streamsize>(picture->size()));
    if (out.good()) {
      out.close();
      file.full_path = smaller;
      file.size = picture->size();
      reduced++;
    }
  }
}

// A folder that is gone at the end.
class TemporaryFolder {
 public:
  explicit TemporaryFolder(fs::path path) : path_(std::move(path)) {
    fs::create_directories(path_);
  }
  ~TemporaryFolder() {
    std::error_code error;
    fs::remove_all(path_, error);
  }

  TemporaryFolder(const TemporaryFolder&) = delete;
  TemporaryFolder& operator=(const TemporaryFolder&) = delete;

  const fs::path& path() const { return path_; }

 private:
  fs::path path_;
};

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
      "{} files, {:.1f} MB, {} sources left out, {} assets made smaller, {} "
      "could not be baked",
      files, static_cast<double>(bytes) / 1e6, left_out, reduced, bake.failed);
}

std::expected<AssetExportSummary, std::string> ExportAssets(
    const fs::path& export_dir, bool with_engine,
    const PlatformProfile& profile) {
  AssetExportSummary summary;
  summary.bake = BakeAllAssets();

  std::error_code error;
  fs::create_directories(export_dir, error);
  if (error) {
    return std::unexpected("There is no writing to " + export_dir.string());
  }
  RemoveOldArchives(export_dir);
  const TemporaryFolder smaller(export_dir / "smaller_assets");
  const std::set<std::string> skies = FindSkyPictures();
  const BakedAssets baked =
      CollectBaked(with_engine, profile, smaller.path(), summary.reduced);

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
    ReduceSkies(*files, mount, skies, profile, smaller.path(),
                summary.reduced);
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
