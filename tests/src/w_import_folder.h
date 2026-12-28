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
#include <fstream>
#include <memory>
#include <string>

#include <urkern/thread_pool.h>

#include "asset/w_asset_manager.h"
#include "game/w_game_loader.h"
#include "util/w_command.h"
#include "util/w_vfs.h"
#include "w_engine.h"

namespace wiesel {

// In every file of its own, since the friends below are.
namespace {

// Tests run without Engine::InitEngine. An explicit instantiation may name a
// private member, which is how the engine gets what these need.
std::unique_ptr<AssetManager>& EngineAssets();
std::shared_ptr<VirtualFileSystem>& EngineVfs();
std::unique_ptr<urkern::ThreadPool>& EngineThreads();

template <auto Assets, auto Vfs, auto Threads>
struct OpenEngine {
  friend std::unique_ptr<AssetManager>& EngineAssets() { return *Assets; }
  friend std::shared_ptr<VirtualFileSystem>& EngineVfs() { return *Vfs; }
  friend std::unique_ptr<urkern::ThreadPool>& EngineThreads() {
    return *Threads;
  }
};
template struct OpenEngine<&Engine::asset_manager_, &Engine::vfs_,
                           &Engine::thread_pool_>;

// An engine with nothing but a folder of assets, put back after the test.
struct ImportFolder {
  explicit ImportFolder(const char* name)
      : assets(std::make_unique<AssetManager>()),
        vfs(std::make_shared<VirtualFileSystem>()) {
    root = std::filesystem::temp_directory_path() / "wiesel_import" / name;
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);
    vfs->Mount("app://", root);
    std::swap(EngineAssets(), assets);
    std::swap(EngineVfs(), vfs);
    DeveloperConsole::Init();
  }

  ~ImportFolder() {
    DeveloperConsole::Cleanup();
    std::swap(EngineAssets(), assets);
    std::swap(EngineVfs(), vfs);
    std::filesystem::remove_all(root);
  }

  void Write(const std::string& name, const std::string& text) const {
    std::filesystem::create_directories((root / name).parent_path());
    std::ofstream(root / name) << text;
  }

  static AssetHandle Import(const std::string& name, AssetType type) {
    return GameLoader::ImportAsset(VirtualFileSystem::Stem(name), type,
                                   "app://" + name);
  }

  std::filesystem::path root;
  std::unique_ptr<AssetManager> assets;
  std::shared_ptr<VirtualFileSystem> vfs;
};

}  // namespace

}  // namespace wiesel
