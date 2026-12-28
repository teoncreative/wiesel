//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

//
// Created by Metehan Gezer on 10.02.2026.
//

#include "asset/w_asset_manager.h"
#include "asset/w_asset_registry.h"
#include "events/w_appevents.h"
#include <urkern/thread_pool.h>
#include "w_engine.h"

namespace wiesel {

const char* AssetTypeToString(AssetType type) {
  switch (type) {
    case AssetType::None:
      return "None";
    case AssetType::Texture:
      return "Texture";
    case AssetType::Model:
      return "Model";
    case AssetType::Material:
      return "Material";
    case AssetType::Shader:
      return "Shader";
    case AssetType::Sprite:
      return "Sprite";
    case AssetType::Skybox:
      return "Skybox";
    case AssetType::Font:
      return "Font";
    case AssetType::Script:
      return "Script";
    case AssetType::Scene:
      return "Scene";
    case AssetType::Prefab:
      return "Prefab";
    case AssetType::Audio:
      return "Audio";
    case AssetType::AnimClip:
      return "AnimClip";
    case AssetType::AnimController:
      return "AnimController";
    case AssetType::UIDocument:
      return "UIDocument";
    case AssetType::UIStylesheet:
      return "UIStylesheet";
    case AssetType::CursorSet:
      return "CursorSet";
    case AssetType::MeshCollider:
      return "MeshCollider";
    case AssetType::ParticleEffect:
      return "ParticleEffect";
    case AssetType::Text:
      return "Text";
    default:
      return "Unknown";
  }
}

AssetType AssetTypeFromString(std::string_view s) {
  if (s == "Text") {
    return AssetType::Text;
  }
  if (s == "Texture") {
    return AssetType::Texture;
  }
  if (s == "Model") {
    return AssetType::Model;
  }
  if (s == "Material") {
    return AssetType::Material;
  }
  if (s == "Shader") {
    return AssetType::Shader;
  }
  if (s == "Sprite") {
    return AssetType::Sprite;
  }
  if (s == "Skybox") {
    return AssetType::Skybox;
  }
  if (s == "Font") {
    return AssetType::Font;
  }
  if (s == "Script") {
    return AssetType::Script;
  }
  if (s == "Scene") {
    return AssetType::Scene;
  }
  if (s == "Prefab") {
    return AssetType::Prefab;
  }
  if (s == "Audio") {
    return AssetType::Audio;
  }
  if (s == "AnimClip") {
    return AssetType::AnimClip;
  }
  if (s == "AnimController") {
    return AssetType::AnimController;
  }
  if (s == "UIDocument") {
    return AssetType::UIDocument;
  }
  if (s == "UIStylesheet") {
    return AssetType::UIStylesheet;
  }
  if (s == "MeshCollider") {
    return AssetType::MeshCollider;
  }
  if (s == "ParticleEffect") {
    return AssetType::ParticleEffect;
  }
  return AssetType::None;
}

AssetHandle AssetManager::Register(const std::string& name, AssetType type,
                                   const std::string& virtual_source_path) {
  AssetHandle handle;
  const AssetMetadata* meta_ptr = nullptr;
  {
    std::unique_lock lock(registry_mutex_);
    if (!virtual_source_path.empty()) {
      auto pit = path_index_.find(virtual_source_path);
      if (pit != path_index_.end()) {
        LOG_WARN("Asset with source path '{}' already registered as '{}'",
                 virtual_source_path, registry_[pit->second]->metadata.name);
        return pit->second;
      }
    }

    handle = AssetHandle::Generate();

    auto entry = std::make_unique<AssetEntry>();
    entry->metadata.handle = handle;
    entry->metadata.type = type;
    entry->metadata.name = name;
    entry->metadata.virtual_source_path = virtual_source_path;

    auto [it, _] = registry_.emplace(handle, std::move(entry));
    meta_ptr = &it->second->metadata;

    if (!virtual_source_path.empty()) {
      path_index_[virtual_source_path] = handle;
    }

    LOG_DEBUG("Registered asset '{}' [{}] path='{}' = {}", name,
              AssetTypeToString(type), virtual_source_path, handle.ToString());
  }

  // Fire callbacks outside lock to avoid deadlocks
  for (const auto& cb : on_registered_callbacks_) {
    cb(handle, *meta_ptr);
  }

  return handle;
}

bool AssetManager::Register(AssetHandle handle, const std::string& name,
                            AssetType type,
                            const std::string& virtual_source_path) {
  const AssetMetadata* meta_ptr = nullptr;
  {
    std::unique_lock lock(registry_mutex_);
    if (!handle.IsValid()) {
      DCON_LOG_ERROR("Cannot register asset with nil handle.");
      return false;
    }
    if (registry_.contains(handle)) {
      DCON_LOG_ERROR("Asset with handle {} was already registered.",
                     handle.ToString());
      return false;
    }

    auto entry = std::make_unique<AssetEntry>();
    entry->metadata.handle = handle;
    entry->metadata.type = type;
    entry->metadata.name = name;
    entry->metadata.virtual_source_path = virtual_source_path;

    auto [it, _] = registry_.emplace(handle, std::move(entry));
    meta_ptr = &it->second->metadata;

    if (!virtual_source_path.empty()) {
      path_index_.try_emplace(virtual_source_path, handle);
    }
  }

  for (const auto& cb : on_registered_callbacks_) {
    cb(handle, *meta_ptr);
  }

  return true;
}

void AssetManager::Unregister(AssetHandle handle) {
  std::unique_ptr<AssetEntry> entry;
  {
    std::unique_lock lock(registry_mutex_);
    auto it = registry_.find(handle);
    if (it == registry_.end()) {
      return;
    }

    // Move entry out so metadata stays alive for callbacks after erase
    entry = std::move(it->second);
    const auto& meta = entry->metadata;
    if (!meta.virtual_source_path.empty()) {
      path_index_.erase(meta.virtual_source_path);
    }
    registry_.erase(it);
  }

  for (const auto& cb : on_unregistered_callbacks_) {
    cb(handle, entry->metadata);
  }
}

void AssetManager::Move(AssetHandle handle, const std::string& name,
                        const std::string& virtual_source_path) {
  std::unique_lock lock(registry_mutex_);
  auto it = registry_.find(handle);
  if (it == registry_.end()) {
    return;
  }
  AssetMetadata& meta = it->second->metadata;
  auto indexed = path_index_.find(meta.virtual_source_path);
  if (indexed != path_index_.end() && indexed->second == handle) {
    path_index_.erase(indexed);
  }
  meta.name = name;
  meta.virtual_source_path = virtual_source_path;
  path_index_[virtual_source_path] = handle;
}

void AssetManager::OnAssetRegistered(AssetCallback callback) {
  on_registered_callbacks_.push_back(std::move(callback));
}

void AssetManager::OnAssetUnregistered(AssetCallback callback) {
  on_unregistered_callbacks_.push_back(std::move(callback));
}

// Metadata queries

bool AssetManager::HasAsset(AssetHandle handle) const {
  std::shared_lock lock(registry_mutex_);
  return registry_.contains(handle);
}

const AssetMetadata* AssetManager::GetMetadata(AssetHandle handle) const {
  std::shared_lock lock(registry_mutex_);
  auto it = registry_.find(handle);
  if (it == registry_.end()) {
    return nullptr;
  }
  return &it->second->metadata;
}

AssetHandle AssetManager::FindBySourcePath(
    const std::string& virtual_source_path) const {
  std::shared_lock lock(registry_mutex_);
  auto it = path_index_.find(virtual_source_path);
  if (it != path_index_.end()) {
    return it->second;
  }
  return kNullAssetHandle;
}

std::vector<AssetHandle> AssetManager::GetAllOfType(AssetType type) const {
  std::shared_lock lock(registry_mutex_);
  std::vector<AssetHandle> result;
  for (const auto& [handle, entry] : registry_) {
    if (entry->metadata.type == type) {
      result.push_back(handle);
    }
  }
  return result;
}

std::vector<AssetHandle> AssetManager::GetAll() const {
  std::shared_lock lock(registry_mutex_);
  std::vector<AssetHandle> result;
  result.reserve(registry_.size());
  for (const auto& [handle, entry] : registry_) {
    result.push_back(handle);
  }
  return result;
}

size_t AssetManager::GetAssetCount() const {
  std::shared_lock lock(registry_mutex_);
  return registry_.size();
}

AssetManager::AssetStats AssetManager::GetStats() const {
  std::shared_lock lock(registry_mutex_);
  AssetStats stats;
  stats.total = registry_.size();
  for (const auto& [handle, entry] : registry_) {
    switch (entry->metadata.load_state.load()) {
      case AssetLoadState::Loaded:
        stats.loaded++;
        break;
      case AssetLoadState::Loading:
        stats.loading++;
        break;
      case AssetLoadState::Failed:
        stats.failed++;
        break;
      default:
        stats.unloaded++;
        break;
    }
  }
  return stats;
}

// Load state

bool AssetManager::SetLoadState(AssetHandle handle, AssetLoadState expected,
                                AssetLoadState new_state) {
  std::shared_lock lock(registry_mutex_);
  auto it = registry_.find(handle);
  if (it != registry_.end()) {
    return it->second->metadata.load_state.compare_exchange_strong(expected,
                                                                   new_state);
  }
  return false;
}

AssetLoadState AssetManager::GetLoadState(AssetHandle handle) const {
  std::shared_lock lock(registry_mutex_);
  auto it = registry_.find(handle);
  if (it != registry_.end()) {
    return it->second->metadata.load_state;
  }
  return AssetLoadState::Unloaded;
}

// Resource lifecycle

bool AssetManager::IsLoaded(AssetHandle handle) const {
  std::shared_lock lock(registry_mutex_);
  auto it = registry_.find(handle);
  return it != registry_.end() && it->second->HasAnyResource();
}

void AssetManager::Unload(AssetHandle handle) {
  bool had_resource = false;
  std::vector<AssetHandle> dependents;
  {
    std::unique_lock lock(registry_mutex_);
    auto it = registry_.find(handle);
    if (it != registry_.end() && it->second->HasAnyResource()) {
      it->second->resources.clear();
      it->second->metadata.load_state.store(AssetLoadState::Unloaded);
      it->second->metadata.load_progress.store(0.0f);
      had_resource = true;
    }
    auto dep_it = parent_to_dependents_.find(handle);
    if (dep_it != parent_to_dependents_.end()) {
      dependents.assign(dep_it->second.begin(), dep_it->second.end());
    }
  }

  // Broadcast event and cascade outside lock
  if (had_resource) {
    AssetUnloadedEvent event(handle);
    Engine::BroadcastEvent(event);
  }
  for (const auto& dep : dependents) {
    Unload(dep);
  }
}

void AssetManager::UnloadAll() {
  std::unique_lock lock(registry_mutex_);
  for (auto& [handle, entry] : registry_) {
    entry->resources.clear();
  }
}

uint32_t AssetManager::GetVersion(AssetHandle handle) const {
  std::shared_lock lock(registry_mutex_);
  auto it = registry_.find(handle);
  if (it == registry_.end()) {
    return 0;
  }
  return it->second->version;
}

void AssetManager::ReloadAllOfType(AssetType type) {
  std::vector<AssetHandle> to_reload;
  {
    std::shared_lock lock(registry_mutex_);
    for (auto& [handle, entry] : registry_) {
      if (entry->metadata.type == type && entry->HasAnyResource()) {
        to_reload.push_back(handle);
      }
    }
    if (!AssetRegistry::HasLoader(type)) {
      return;
    }
  }

  // Async reload: keep old resource alive (shared_ptr refs hold it),
  // reset state so the loader can re-run, then queue async load.
  // Store<T> in the loader replaces the resource and bumps version.
  // TextureSlot::Resolve() detects the version change on next access.
  for (AssetHandle handle : to_reload) {
    {
      std::unique_lock lock(registry_mutex_);
      auto it = registry_.find(handle);
      if (it == registry_.end()) {
        continue;
      }
      it->second->metadata.load_state = AssetLoadState::Unloaded;
    }
    LoadAsync(handle);
  }
}

void AssetManager::AddDependency(AssetHandle dependent, AssetHandle parent) {
  std::unique_lock lock(registry_mutex_);
  if (!dependent.IsValid() || !parent.IsValid()) {
    return;
  }
  parent_to_dependents_[parent].insert(dependent);
  dependent_to_parents_[dependent].insert(parent);
}

void AssetManager::RemoveDependencies(AssetHandle dependent) {
  std::unique_lock lock(registry_mutex_);
  auto it = dependent_to_parents_.find(dependent);
  if (it == dependent_to_parents_.end()) {
    return;
  }
  for (const auto& parent : it->second) {
    auto p_it = parent_to_dependents_.find(parent);
    if (p_it != parent_to_dependents_.end()) {
      p_it->second.erase(dependent);
      if (p_it->second.empty()) {
        parent_to_dependents_.erase(p_it);
      }
    }
  }
  dependent_to_parents_.erase(it);
}

std::vector<AssetHandle> AssetManager::GetDependents(AssetHandle parent) const {
  std::shared_lock lock(registry_mutex_);
  auto it = parent_to_dependents_.find(parent);
  if (it == parent_to_dependents_.end()) {
    return {};
  }
  return {it->second.begin(), it->second.end()};
}

void AssetManager::Clear() {
  std::unique_lock lock(registry_mutex_);
  registry_.clear();
  path_index_.clear();
  parent_to_dependents_.clear();
  dependent_to_parents_.clear();
}

void AssetManager::ClearByPathPrefix(const std::string& prefix) {
  if (prefix.empty()) {
    return;
  }

  std::vector<AssetHandle> to_remove;
  {
    std::shared_lock lock(registry_mutex_);
    to_remove.reserve(registry_.size());
    for (const auto& [handle, entry] : registry_) {
      const std::string& path = entry->metadata.virtual_source_path;
      if (path.size() >= prefix.size() &&
          path.compare(0, prefix.size(), prefix) == 0) {
        to_remove.push_back(handle);
      }
    }
  }

  for (AssetHandle handle : to_remove) {
    Unload(handle);
    Unregister(handle);
  }
}

// What this thread is loading, outermost first. An asset that needs itself
// would wait forever.
static thread_local std::vector<AssetHandle> tl_running_loads;

bool AssetManager::LoadSync(AssetHandle handle) {
  AssetType type;
  {
    std::shared_lock lock(registry_mutex_);
    auto it = registry_.find(handle);
    if (it == registry_.end()) {
      return false;
    }
    auto& meta = it->second->metadata;
    if (meta.load_state == AssetLoadState::Loaded) {
      return true;
    }
    type = meta.type;
  }

  const auto* desc = AssetRegistry::Get(type);
  if (!desc || !desc->Load) {
    LOG_WARN("No loader registered for asset type: {}",
             AssetTypeToString(type));
    return false;
  }

  // A load that is still queued is taken over instead of waited for, or the
  // threads of the pool could all wait for loads behind them in the queue.
  if (SetLoadState(handle, AssetLoadState::Unloaded,
                   AssetLoadState::Loading) ||
      TakeQueuedLoad(handle)) {
    return RunLoader(handle, desc->Load);
  }
  if (std::ranges::find(tl_running_loads, handle) != tl_running_loads.end()) {
    return false;
  }
  std::unique_lock<std::mutex> lock(in_flight_mutex_);
  load_finished_cv_.wait(lock, [this, handle]() {
    return GetLoadState(handle) != AssetLoadState::Loading;
  });
  return GetLoadState(handle) == AssetLoadState::Loaded;
}

bool AssetManager::RunLoader(AssetHandle handle,
                             const std::function<bool(AssetHandle)>& loader) {
  tl_running_loads.push_back(handle);
  bool success = loader(handle);
  tl_running_loads.pop_back();
  FinishLoad(handle, success);
  return success;
}

void AssetManager::FinishLoad(AssetHandle handle, bool success) {
  SetLoadState(handle, AssetLoadState::Loading,
               success ? AssetLoadState::Loaded : AssetLoadState::Failed);
  // Locked, so that nobody misses it between looking and going to sleep.
  std::lock_guard<std::mutex> lock(in_flight_mutex_);
  load_finished_cv_.notify_all();
}

bool AssetManager::TakeQueuedLoad(AssetHandle handle) {
  std::lock_guard<std::mutex> lock(in_flight_mutex_);
  return queued_loads_.erase(handle) > 0;
}

void AssetManager::LoadAsync(AssetHandle handle) {
  if (shutting_down_.load(std::memory_order_acquire)) {
    return;
  }

  AssetType type;
  {
    std::shared_lock lock(registry_mutex_);
    auto it = registry_.find(handle);
    if (it == registry_.end()) {
      return;
    }
    auto& meta = it->second->metadata;
    if (meta.load_state == AssetLoadState::Loaded ||
        meta.load_state == AssetLoadState::Loading) {
      return;
    }
    type = meta.type;
  }

  const auto* desc = AssetRegistry::Get(type);
  if (!desc || !desc->Load) {
    LOG_WARN("No loader registered for asset type: {}",
             AssetTypeToString(type));
    return;
  }

  if (!SetLoadState(handle, AssetLoadState::Unloaded,
                    AssetLoadState::Loading)) {
    return;
  }

  in_flight_async_loads_.fetch_add(1, std::memory_order_relaxed);
  {
    std::lock_guard<std::mutex> lock(in_flight_mutex_);
    queued_loads_.insert(handle);
  }
  // Capture the Load function by value for thread safety
  auto load_fn = desc->Load;
  Engine::thread_pool().Submit([this, handle, load_fn]() {
    // If shutdown began after this task was queued but before a worker
    // picked it up, bail without touching any loader code - the loader
    // dereferences Engine::renderer()/vfs() which may already be gone.
    if (TakeQueuedLoad(handle)) {
      if (shutting_down_.load(std::memory_order_acquire)) {
        FinishLoad(handle, false);
      } else {
        RunLoader(handle, load_fn);
      }
    }

    std::lock_guard<std::mutex> lock(in_flight_mutex_);
    if (in_flight_async_loads_.fetch_sub(1, std::memory_order_acq_rel) == 1) {
      in_flight_cv_.notify_all();
    }
  });
}

void AssetManager::WaitForAsyncLoads() {
  shutting_down_.store(true, std::memory_order_release);
  std::unique_lock<std::mutex> lock(in_flight_mutex_);
  in_flight_cv_.wait(lock, [this]() {
    return in_flight_async_loads_.load(std::memory_order_acquire) == 0;
  });
}

void AssetManager::LoadAllOfType(AssetType type, bool async) {
  std::vector<AssetHandle> to_load;
  {
    std::shared_lock lock(registry_mutex_);
    for (auto& [handle, entry] : registry_) {
      if (entry->metadata.type == type &&
          entry->metadata.load_state == AssetLoadState::Unloaded) {
        to_load.push_back(handle);
      }
    }
  }
  for (AssetHandle handle : to_load) {
    if (async) {
      LoadAsync(handle);
    } else {
      LoadSync(handle);
    }
  }
}

}  // namespace wiesel
