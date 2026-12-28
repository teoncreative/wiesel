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
#include <thread>

#include "asset/w_asset_links.h"
#include "asset/w_asset_registry.h"
#include "asset/w_model_loader.h"
#include "rendering/w_skybox.h"
#include "w_engine.h"
#include "w_import_folder.h"
#include "w_test.h"

using namespace wiesel;

WIESEL_TEST(ImportedAssetKeepsItsHandleWhenItMoves) {
  ImportFolder folder("move");
  folder.Write("a.wav", "sound");
  AssetHandle handle = folder.Import("a.wav", AssetType::Audio);
  EXPECT_TRUE(handle.IsValid());

  std::filesystem::create_directories(folder.root / "sounds");
  EXPECT_TRUE(Engine::vfs()->RenameFile("app://a.wav", "app://sounds/b.wav"));
  EXPECT_TRUE(folder.Import("sounds/b.wav", AssetType::Audio) == handle);

  const AssetManager& manager = Engine::asset_manager();
  const AssetMetadata* meta = manager.GetMetadata(handle);
  EXPECT_TRUE(meta && meta->virtual_source_path == "app://sounds/b.wav");
  EXPECT_TRUE(meta && meta->name == "b");
  EXPECT_TRUE(manager.FindBySourcePath("app://sounds/b.wav") == handle);
  EXPECT_TRUE(!manager.FindBySourcePath("app://a.wav").IsValid());
}

WIESEL_TEST(CopyWithTheSameHandleIsLeftOut) {
  ImportFolder folder("twin");
  folder.Write("a.wav", "sound");
  AssetHandle handle = folder.Import("a.wav", AssetType::Audio);
  // As a file manager copies it, .meta and all.
  std::filesystem::copy_file(folder.root / "a.wav", folder.root / "b.wav");
  std::filesystem::copy_file(folder.root / "a.wav.meta",
                             folder.root / "b.wav.meta");

  EXPECT_TRUE(!folder.Import("b.wav", AssetType::Audio).IsValid());
  const AssetMetadata* meta = Engine::asset_manager().GetMetadata(handle);
  EXPECT_TRUE(meta && meta->virtual_source_path == "app://a.wav");
}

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

// Loads texts through `load`, with one thread for loads in the background.
struct SlowLoads {
  explicit SlowLoads(std::function<bool(AssetHandle)> load) {
    AssetTypeDesc desc;
    desc.Load = std::move(load);
    AssetRegistry::Register(AssetType::Text, desc);
    EngineThreads() = std::make_unique<urkern::ThreadPool>(1);
  }

  ~SlowLoads() {
    EngineThreads().reset();
    AssetRegistry::Register(AssetType::Text, {});
  }
};

WIESEL_TEST(LoadSyncWaitsForALoadInTheBackground) {
  ImportFolder folder("wait");
  folder.Write("a.txt", "text");
  AssetHandle text = folder.Import("a.txt", AssetType::Text);
  std::atomic<int> loads = 0;
  std::atomic<bool> begun = false;
  SlowLoads slow([&](AssetHandle) {
    begun = true;
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    loads++;
    return true;
  });

  AssetManager& manager = Engine::asset_manager();
  manager.LoadAsync(text);
  while (!begun) {
    std::this_thread::yield();
  }
  EXPECT_TRUE(manager.LoadSync(text));
  EXPECT_TRUE(loads == 1);
}

WIESEL_TEST(LoadSyncTakesOverAQueuedLoad) {
  ImportFolder folder("queue");
  folder.Write("a.txt", "text");
  AssetHandle text = folder.Import("a.txt", AssetType::Text);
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
    Engine::asset_manager().LoadAsync(text);
    EXPECT_TRUE(Engine::asset_manager().LoadSync(text));
    release = true;
  }
  // The thread got to it later and left it alone.
  EXPECT_TRUE(loads == 1);
}

WIESEL_TEST(PendingLoadsCountUntilTheyAreDone) {
  ImportFolder folder("pending");
  folder.Write("a.txt", "text");
  folder.Write("b.txt", "text");
  std::atomic<bool> release = false;
  SlowLoads slow([&](AssetHandle) {
    while (!release) {
      std::this_thread::yield();
    }
    return true;
  });
  AssetManager& manager = Engine::asset_manager();
  EXPECT_TRUE(manager.GetPendingLoads() == 0);
  // One runs, the other waits for the only thread.
  manager.LoadAsync(folder.Import("a.txt", AssetType::Text));
  manager.LoadAsync(folder.Import("b.txt", AssetType::Text));
  const uint32_t pending = manager.GetPendingLoads();
  release = true;
  while (manager.GetPendingLoads() > 0) {
    std::this_thread::yield();
  }
  EXPECT_TRUE(pending == 2);
}

WIESEL_TEST(AssetThatNeedsItselfDoesNotHang) {
  ImportFolder folder("self");
  folder.Write("a.txt", "text");
  AssetHandle text = folder.Import("a.txt", AssetType::Text);
  bool inner = true;
  SlowLoads slow([&](AssetHandle handle) {
    inner = Engine::asset_manager().LoadSync(handle);
    return true;
  });
  EXPECT_TRUE(Engine::asset_manager().LoadSync(text));
  EXPECT_TRUE(!inner);
}

WIESEL_TEST(ModelLinksAreCompleteOnceEveryNameHasAHandle) {
  ImportFolder folder("links");
  folder.Write("gun.obj",
               "mtllib gun.mtl\nv 0 0 0\nv 1 0 0\nv 0 1 0\nvt 0 0\nusemtl "
               "steel\nf 1/1 2/1 3/1\n");
  folder.Write("gun.mtl", "newmtl steel\nKd 1 1 1\nmap_Kd skins/gun.png\n");
  AssetHandle gun = folder.Import("gun.obj", AssetType::Model);
  EXPECT_TRUE(!AreModelLinksComplete(gun));

  // Assimp adds a material of its own to an .obj. No mesh uses it, so it does
  // not count.
  AssetLinks links = AssetLinks::Read("app://gun.obj");
  EXPECT_TRUE(links.IsWritable());
  links.Set(AssetLinks::Kind::kMaterial, "steel", AssetHandle::Generate());
  EXPECT_TRUE(links.Save("app://gun.obj", gun));
  EXPECT_TRUE(!AreModelLinksComplete(gun));

  links.Set(AssetLinks::Kind::kTexture, "skins/gun.png",
            AssetHandle::Generate());
  EXPECT_TRUE(links.Save("app://gun.obj", gun));
  EXPECT_TRUE(AreModelLinksComplete(gun));
  EXPECT_TRUE(AssetRegistry::ReadMetaFile("app://gun.obj").handle == gun);
}
