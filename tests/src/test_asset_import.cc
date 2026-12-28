//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>
#include <urkern/thread_pool.h>

#include "asset/w_asset_manager.h"
#include "asset/w_asset_registry.h"
#include "game/w_game_loader.h"
#include "rendering/w_skybox.h"
#include "util/w_command.h"
#include "util/w_vfs.h"
#include "w_engine.h"
#include "w_test.h"

using namespace wiesel;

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

WIESEL_TEST(SkyboxFindsItsFilesByHandle) {
  ImportFolder folder("sky");
  InitializeAssetRegistry();
  folder.Write("pictures/sky.png", "not read here");
  AssetHandle picture = folder.Import("pictures/sky.png", AssetType::Texture);
  folder.Write("sky.wskybox", R"({"type": "panorama", "source": ")" +
                                  picture.ToString() + "\"}");
  AssetHandle sky = folder.Import("sky.wskybox", AssetType::Skybox);

  auto data = Engine::asset_manager().LoadAndGet<SkyboxAssetData>(sky);
  EXPECT_TRUE(data != nullptr);
  std::vector<std::string> files = FindSkyboxFiles(*data);
  EXPECT_TRUE(files.size() == 1 && files[0] == "app://pictures/sky.png");

  // One face alone is no cubemap.
  data->type = SkyboxType::Cubemap;
  data->face_handles[0] = picture;
  EXPECT_TRUE(FindSkyboxFiles(*data).empty());
  data->face_handles.fill(picture);
  EXPECT_TRUE(FindSkyboxFiles(*data).size() == 6);
}

// Loads fonts through `load`, with one thread for loads in the background.
struct SlowLoads {
  explicit SlowLoads(std::function<bool(AssetHandle)> load) {
    AssetTypeDesc desc;
    desc.Load = std::move(load);
    AssetRegistry::Register(AssetType::Font, desc);
    EngineThreads() = std::make_unique<urkern::ThreadPool>(1);
  }

  ~SlowLoads() {
    EngineThreads().reset();
    AssetRegistry::Register(AssetType::Font, {});
  }
};

WIESEL_TEST(LoadSyncWaitsForALoadInTheBackground) {
  ImportFolder folder("wait");
  folder.Write("a.ttf", "font");
  AssetHandle font = folder.Import("a.ttf", AssetType::Font);
  std::atomic<int> loads = 0;
  std::atomic<bool> begun = false;
  SlowLoads slow([&](AssetHandle) {
    begun = true;
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    loads++;
    return true;
  });

  AssetManager& manager = Engine::asset_manager();
  manager.LoadAsync(font);
  while (!begun) {
    std::this_thread::yield();
  }
  EXPECT_TRUE(manager.LoadSync(font));
  EXPECT_TRUE(loads == 1);
}

WIESEL_TEST(LoadSyncTakesOverAQueuedLoad) {
  ImportFolder folder("queue");
  folder.Write("a.ttf", "font");
  AssetHandle font = folder.Import("a.ttf", AssetType::Font);
  std::atomic<int> loads = 0;
  std::atomic<bool> release = false;
  {
    SlowLoads slow([&](AssetHandle) {
      loads++;
      return true;
    });
    // The only thread is busy until this load is done.
    Engine::thread_pool().Submit([&]() {
      while (!release) {
        std::this_thread::yield();
      }
    });
    Engine::asset_manager().LoadAsync(font);
    EXPECT_TRUE(Engine::asset_manager().LoadSync(font));
    release = true;
  }
  // The thread got to it later and left it alone.
  EXPECT_TRUE(loads == 1);
}

WIESEL_TEST(AssetThatNeedsItselfDoesNotHang) {
  ImportFolder folder("self");
  folder.Write("a.ttf", "font");
  AssetHandle font = folder.Import("a.ttf", AssetType::Font);
  bool inner = true;
  SlowLoads slow([&](AssetHandle handle) {
    inner = Engine::asset_manager().LoadSync(handle);
    return true;
  });
  EXPECT_TRUE(Engine::asset_manager().LoadSync(font));
  EXPECT_TRUE(!inner);
}
