//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "asset/w_asset_baker.h"

#include <latch>
#include <thread>

#include "asset/w_asset_manager.h"
#include "asset/w_model_loader.h"
#include "asset/w_texture_loader.h"
#include "rendering/w_skybox.h"
#include "w_engine.h"

namespace wiesel {

namespace {

// Runs `work` for every asset on the thread pool and waits for all of them.
void ForEachInPool(const std::vector<AssetHandle>& assets,
                   const std::function<void(const AssetHandle&)>& work) {
  std::latch done(static_cast<ptrdiff_t>(assets.size()));
  for (const AssetHandle& handle : assets) {
    Engine::thread_pool().Submit([&work, &done, handle]() {
      work(handle);
      done.count_down();
    });
  }
  done.wait();
}

// Loading a model bakes it, and gives what it uses its handles.
void BakeModels(BakeSummary& summary) {
  AssetManager& manager = Engine::asset_manager();
  std::vector<AssetHandle> all = manager.GetAllOfType(AssetType::Model);
  std::erase_if(all, [&](const AssetHandle& handle) {
    const AssetMetadata* meta = manager.GetMetadata(handle);
    // The built-in shapes have no file.
    return !meta || !Engine::vfs()->FileExists(meta->virtual_source_path);
  });
  std::mutex mutex;
  std::vector<AssetHandle> stale;
  ForEachInPool(all, [&](const AssetHandle& handle) {
    const AssetMetadata* meta = manager.GetMetadata(handle);
    if (ModelBakeKey(*meta) ? !IsModelBaked(handle)
                            : !AreModelLinksComplete(handle)) {
      std::lock_guard lock(mutex);
      stale.push_back(handle);
    }
  });
  summary.fresh += all.size() - stale.size();

  std::vector<AssetHandle> loaded_before;
  for (const AssetHandle& handle : stale) {
    if (manager.IsLoaded(handle)) {
      loaded_before.push_back(handle);
      manager.Unload(handle);
    }
    manager.LoadAsync(handle);
  }
  for (const AssetHandle& handle : stale) {
    while (manager.GetLoadState(handle) == AssetLoadState::Loading) {
      Engine::app().ExecuteQueue();
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    // The model counts as loaded a moment before the main thread gets to link
    // its materials and write its .meta.
    Engine::app().ExecuteQueue();
    if (manager.GetLoadState(handle) == AssetLoadState::Loaded) {
      summary.baked++;
    } else {
      summary.failed++;
      LOG_ERROR("Could not bake {}",
                manager.GetMetadata(handle)->virtual_source_path);
    }
    if (std::ranges::find(loaded_before, handle) == loaded_before.end()) {
      manager.Unload(handle);
    }
  }
}

void BakeTextures(BakeSummary& summary) {
  AssetManager& manager = Engine::asset_manager();
  const std::set<std::string> skies = FindSkyPictures();
  std::vector<AssetHandle> all = manager.GetAllOfType(AssetType::Texture);
  std::erase_if(all, [&](const AssetHandle& handle) {
    const AssetMetadata* meta = manager.GetMetadata(handle);
    return !meta || !TextureBakeKey(*meta) ||
           skies.contains(meta->virtual_source_path) ||
           !Engine::vfs()->FileExists(meta->virtual_source_path.substr(
               0, meta->virtual_source_path.find('#')));
  });
  std::atomic<size_t> fresh = 0;
  std::atomic<size_t> failed = 0;
  ForEachInPool(all, [&](const AssetHandle& handle) {
    const AssetMetadata* meta = manager.GetMetadata(handle);
    if (BakeCache::FreshSources(handle, *TextureBakeKey(*meta))) {
      fresh++;
    } else if (!LoadTextureImage(handle)) {
      failed++;
      LOG_ERROR("Could not bake {}", meta->virtual_source_path);
    }
  });
  summary.fresh += fresh;
  summary.failed += failed;
  summary.baked += all.size() - fresh - failed;
}

void BakeSkies(BakeSummary& summary) {
  std::vector<AssetHandle> stale =
      Engine::asset_manager().GetAllOfType(AssetType::Skybox);
  summary.fresh += std::erase_if(stale, IsSkyLightBaked);
  for (const AssetHandle& handle : stale) {
    if (BakeSkyLight(handle)) {
      summary.baked++;
    } else {
      summary.failed++;
    }
  }
}

}  // namespace

std::set<std::string> FindSkyPictures() {
  AssetManager& manager = Engine::asset_manager();
  std::set<std::string> files = {kDefaultSkyboxFile};
  for (const AssetHandle& handle : manager.GetAllOfType(AssetType::Skybox)) {
    if (auto skybox = manager.LoadAndGet<SkyboxAssetData>(handle)) {
      for (std::string& file : FindSkyboxFiles(*skybox)) {
        files.insert(std::move(file));
      }
    }
  }
  return files;
}

BakeSummary BakeAllAssets() {
  PROFILE_ZONE_SCOPED();
  BakeSummary summary;
  if (!BakeCache::IsWritable()) {
    LOG_WARN("There is no cache to bake assets into");
    return summary;
  }
  const float start = Time::GetTime();
  // Models first: the textures inside them become known by it.
  BakeModels(summary);
  BakeTextures(summary);
  BakeSkies(summary);
  LOG_INFO("Baked {} assets in {:.1f} s, {} were up to date, {} failed",
           summary.baked, Time::GetTime() - start, summary.fresh,
           summary.failed);
  return summary;
}

}  // namespace wiesel
