//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "asset/w_asset_properties.h"
#include "asset/w_asset_registry.h"
#include "asset/w_image_file.h"
#include "asset/w_texture_loader.h"
#include "game/w_asset_export.h"
#include "w_import_folder.h"
#include "w_test.h"

using namespace wiesel;

namespace {

// An uncompressed .tga of one color, stored as blue, green, red, alpha.
std::string Picture(uint8_t size, const std::string& bgra) {
  std::string file(18, '\0');
  file[2] = 2;
  file[12] = static_cast<char>(size);
  file[14] = static_cast<char>(size);
  file[16] = 32;
  file[17] = 8;
  for (int i = 0; i < size * size; i++) {
    file += bgra;
  }
  return file;
}

// A game with its engine, ready to export. The threads are the ones that bake.
struct SmallGame {
  explicit SmallGame(const std::string& name)
      : folder((name + "/assets").c_str()),
        engine(folder.root.parent_path() / "engine"),
        exported(folder.root.parent_path() / "exported") {
    InitializeAssetRegistry();
    std::filesystem::create_directories(engine);
    Engine::vfs()->Mount("engine://", engine);
    BakeCache::MountFor(folder.root);
    EngineThreads() = std::make_unique<urkern::ThreadPool>(2);
  }

  ~SmallGame() {
    EngineThreads().reset();
    std::filesystem::remove_all(folder.root.parent_path());
  }

  // Starts over with nothing but the exported archives.
  void Play() {
    EngineAssets() = std::make_unique<AssetManager>();
    EngineVfs() = std::make_shared<VirtualFileSystem>();
    GameLoader::MountSearchPaths({"."}, exported);
    GameLoader::ScanAssets();
  }

  ImportFolder folder;
  std::filesystem::path engine;
  std::filesystem::path exported;
};

}  // namespace

WIESEL_TEST(ExportedGameHasBakedTexturesWithoutTheirFiles) {
  SmallGame game("export");
  const std::string orange("\x20\x80\xf0\xff", 4);
  game.folder.Write("art/wall.tga", Picture(100, orange));
  game.folder.Write("art/raw.tga", Picture(100, orange));
  game.folder.Write("words.txt", std::string(5000, 'w'));
  game.folder.Write("code.cs", "class Code {}");
  const AssetHandle wall =
      game.folder.Import("art/wall.tga", AssetType::Texture);
  const AssetHandle raw = game.folder.Import("art/raw.tga", AssetType::Texture);
  TextureAssetProperties unbaked;
  unbaked.bake = false;
  AssetRegistry::WriteMetaFile("app://art/raw.tga", raw, AssetType::Texture,
                               &unbaked);
  Engine::asset_manager().Unregister(raw);
  game.folder.Import("art/raw.tga", AssetType::Texture);

  // From an export before, with files the game no longer has.
  std::filesystem::create_directories(game.exported);
  std::ofstream(game.exported / "pak_07.wpak") << "WPAK and more";
  std::ofstream(game.exported / "notes.txt") << "mine";

  auto summary = ExportAssets(game.exported);
  EXPECT_TRUE(summary.has_value());
  EXPECT_TRUE(summary->bake.baked == 1 && summary->bake.failed == 0);
  EXPECT_TRUE(summary->left_out == 2);
  EXPECT_TRUE(!std::filesystem::exists(game.exported / "pak_07.wpak"));
  EXPECT_TRUE(std::filesystem::exists(game.exported / "notes.txt"));
  // The words alone would be 5000 bytes, the raw picture 40000.
  EXPECT_TRUE(summary->bytes < 5000);

  // A second export has nothing left to bake.
  EXPECT_TRUE(ExportAssets(game.exported)->bake.fresh == 1);

  game.Play();
  VirtualFileSystem& vfs = *Engine::vfs();
  EXPECT_TRUE(!vfs.FileExists("app://art/wall.tga"));
  EXPECT_TRUE(!vfs.FileExists("app://code.cs"));
  EXPECT_TRUE(vfs.Open("app://words.txt").Size() == 5000);
  EXPECT_TRUE(!BakeCache::IsWritable());

  const AssetManager& manager = Engine::asset_manager();
  EXPECT_TRUE(manager.FindBySourcePath("app://art/wall.tga") == wall);
  std::optional<TextureImage> image = LoadTextureImage(wall, false);
  EXPECT_TRUE(image && image->Width() == 100);
  EXPECT_TRUE(image->format == TextureImage::Format::kBc7);
  // Whoever wants its pixels still gets them.
  const DecodedTextureData pixels = ReadImageFile("app://art/wall.tga");
  EXPECT_TRUE(pixels && pixels.width == 100);
  EXPECT_NEAR(pixels.pixels[0], 0xf0, 4);
  EXPECT_NEAR(pixels.pixels[2], 0x20, 4);

  EXPECT_TRUE(manager.FindBySourcePath("app://art/raw.tga") == raw);
  EXPECT_TRUE(!LoadTextureImage(raw, false));
  EXPECT_TRUE(ReadImageFile("app://art/raw.tga").width == 100);
}

WIESEL_TEST(ExportedSkyKeepsItsPicture) {
  SmallGame game("sky_export");
  game.folder.Write("sky.tga",
                    Picture(100, std::string("\x20\x80\xf0\xff", 4)));
  const AssetHandle picture =
      game.folder.Import("sky.tga", AssetType::Texture);
  game.folder.Write("sky.wskybox", R"({"type": "panorama", "source": ")" +
                                       picture.ToString() + "\"}");
  game.folder.Import("sky.wskybox", AssetType::Skybox);
  // Even when somebody looked at it as a texture before.
  EXPECT_TRUE(LoadTextureImage(picture).has_value());

  auto summary = ExportAssets(game.exported);
  EXPECT_TRUE(summary && summary->bake.baked == 0 && summary->left_out == 0);
  game.Play();
  EXPECT_TRUE(Engine::vfs()->FileExists("app://sky.tga"));
  EXPECT_TRUE(!BakeCache::Has(picture));
}

WIESEL_TEST(ArchiveGivesBackWhatWentIn) {
  ImportFolder folder("archive");
  std::string noise;
  uint32_t state = 1;
  for (int i = 0; i < 4000; i++) {
    state = state * 1664525 + 1013904223;
    noise += static_cast<char>(state >> 24);
  }
  folder.Write("small.txt", "x");
  folder.Write("text.txt", std::string(100000, 'a') + "end");
  folder.Write("noise.bin", noise);
  auto files = Wpak::CollectFiles(folder.root);
  EXPECT_TRUE(files.has_value());
  const std::filesystem::path out = folder.root.parent_path() / "archive_out";
  auto paths = Wpak::WriteArchive(out, *files, "app://");
  EXPECT_TRUE(paths && paths->size() == 1);
  EXPECT_TRUE(std::filesystem::file_size((*paths)[0]) < 6000);

  auto archive = Wpak::LoadArchive((*paths)[0]);
  EXPECT_TRUE(archive && archive->entries.size() == 3);
  EXPECT_TRUE(archive->entries["app://text.txt"].compressed);
  EXPECT_TRUE(!archive->entries["app://noise.bin"].compressed);
  for (const Wpak::PackEntry& file : *files) {
    auto content = Wpak::ReadEntry(
        *archive, archive->entries["app://" + file.relative_path]);
    EXPECT_TRUE(content && content->size() == file.size);
    std::ifstream in(file.full_path, std::ios::binary);
    EXPECT_TRUE(std::equal(content->begin(), content->end(),
                           std::istreambuf_iterator<char>(in),
                           [](uint8_t a, char b) {
                             return a == static_cast<uint8_t>(b);
                           }));
  }
  std::filesystem::remove_all(out);
}
