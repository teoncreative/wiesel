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
#include "game/w_game_export.h"
#include "game/w_script_protection.h"
#include "rendering/w_skybox.h"
#include "w_import_folder.h"
#include "w_test.h"

using namespace wiesel;

namespace {

// An uncompressed .tga of one color, stored as blue, green, red, alpha.
std::string Picture(uint8_t width, const std::string& bgra,
                    uint8_t height = 0) {
  height = height == 0 ? width : height;
  std::string file(18, '\0');
  file[2] = 2;
  file[12] = static_cast<char>(width);
  file[14] = static_cast<char>(height);
  file[16] = 32;
  file[17] = 8;
  for (int i = 0; i < width * height; i++) {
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
  // A strip of six sides.
  game.folder.Write("sky.tga",
                    Picture(120, std::string("\x20\x80\xf0\xff", 4), 20));
  const AssetHandle picture =
      game.folder.Import("sky.tga", AssetType::Texture);
  game.folder.Write("sky.wskybox", R"({"type": "panorama", "source": ")" +
                                       picture.ToString() + "\"}");
  const AssetHandle sky =
      game.folder.Import("sky.wskybox", AssetType::Skybox);
  // Even when somebody looked at it as a texture before.
  EXPECT_TRUE(LoadTextureImage(picture).has_value());

  auto summary = ExportAssets(game.exported);
  // What is baked is the light of the sky.
  EXPECT_TRUE(summary && summary->bake.baked == 1 && summary->left_out == 0);
  EXPECT_TRUE(ExportAssets(game.exported)->bake.fresh == 1);
  game.Play();
  EXPECT_TRUE(IsSkyLightBaked(sky));
  EXPECT_TRUE(Engine::vfs()->FileExists("app://sky.tga"));
  EXPECT_TRUE(!BakeCache::Has(picture));
}

WIESEL_TEST(ExportForAPhoneMakesAssetsSmaller) {
  SmallGame game("phone_export");
  const std::string orange("\x20\x80\xf0\xff", 4);
  game.folder.Write("wall.tga", Picture(128, orange));
  game.folder.Write("icon.tga", Picture(128, orange));
  game.folder.Write("sky.tga", Picture(128, orange));
  const AssetHandle wall = game.folder.Import("wall.tga", AssetType::Texture);
  const AssetHandle icon = game.folder.Import("icon.tga", AssetType::Texture);
  TextureAssetProperties sprite;
  sprite.asset_type = TextureAssetType::Sprite;
  AssetRegistry::WriteMetaFile("app://icon.tga", icon, AssetType::Texture,
                               &sprite);
  Engine::asset_manager().Unregister(icon);
  game.folder.Import("icon.tga", AssetType::Texture);
  game.folder.Write("sheet.tga", Picture(128, orange));
  const AssetHandle sheet =
      game.folder.Import("sheet.tga", AssetType::Texture);
  game.folder.Write("menu.rcss", "@spritesheet menu { src: sheet.tga; }");
  game.folder.Import("menu.rcss", AssetType::UIStylesheet);
  game.folder.Write("ground.tga", Picture(128, orange));
  const AssetHandle ground =
      game.folder.Import("ground.tga", AssetType::Texture);
  TextureAssetProperties whole;
  whole.max_sizes["mobile"] = 0;
  AssetRegistry::WriteMetaFile("app://ground.tga", ground, AssetType::Texture,
                               &whole);
  Engine::asset_manager().Unregister(ground);
  game.folder.Import("ground.tga", AssetType::Texture);
  game.folder.Write("hero.tga", Picture(128, orange));
  const AssetHandle hero = game.folder.Import("hero.tga", AssetType::Texture);
  TextureAssetProperties character;
  character.max_sizes["mobile"] = 32;
  character.group = TextureGroup::Character;
  AssetRegistry::WriteMetaFile("app://hero.tga", hero, AssetType::Texture,
                               &character);
  Engine::asset_manager().Unregister(hero);
  game.folder.Import("hero.tga", AssetType::Texture);
  const AssetHandle sky = game.folder.Import("sky.tga", AssetType::Texture);
  nlohmann::json skybox = {{"type", "cubemap"}};
  for (const char* face : {"right", "left", "top", "bottom", "front", "back"}) {
    skybox["faces"][face] = sky.ToString();
  }
  game.folder.Write("sky.wskybox", skybox.dump());
  game.folder.Import("sky.wskybox", AssetType::Skybox);

  PlatformProfile phone;
  phone.name = "mobile";
  phone.max_texture_size = 64;
  phone.max_sky_size = 32;
  auto summary = ExportAssets(game.exported, true, phone);
  EXPECT_TRUE(summary && summary->reduced == 3);
  EXPECT_TRUE(!std::filesystem::exists(game.exported / "smaller_assets"));
  // The project still has all of it.
  EXPECT_TRUE(LoadTextureImage(wall, false)->Width() == 128);

  game.Play();
  EXPECT_TRUE(LoadTextureImage(wall, false)->Width() == 64);
  EXPECT_TRUE(LoadTextureImage(icon, false)->Width() == 128);
  EXPECT_TRUE(LoadTextureImage(sheet, false)->Width() == 128);
  EXPECT_TRUE(LoadTextureImage(ground, false)->Width() == 128);
  EXPECT_TRUE(LoadTextureImage(hero, false)->Width() == 32);
  const DecodedTextureData picture = ReadImageFile("app://sky.tga");
  EXPECT_TRUE(picture.width == 32 && picture.height == 32);
  EXPECT_NEAR(picture.pixels[0], 0xf0, 1);
  EXPECT_NEAR(picture.pixels[2], 0x20, 1);
}

WIESEL_TEST(PlatformsOfAGameAreSaved) {
  const std::filesystem::path path =
      std::filesystem::temp_directory_path() / "wiesel_platforms.wgame";
  GameInfo info;
  info.name = "Platforms";
  EXPECT_TRUE(info.FindPlatform("mobile").max_sky_size == 1024);
  // What computers get.
  EXPECT_TRUE(info.FindPlatform("").max_texture_size == 0);
  std::ofstream(path) << R"({"platforms": {"mobile": {"max_sky_size": 512}}})";
  std::shared_ptr<GameInfo> read = GameInfo::Load(path);
  EXPECT_TRUE(read && read->Save(path));
  read = GameInfo::Load(path);
  const PlatformProfile mobile = read->FindPlatform("mobile");
  EXPECT_TRUE(mobile.max_sky_size == 512 && mobile.compact_sounds);
  std::filesystem::remove(path);
}

WIESEL_TEST(ExportedGameTakesTheRestFromTheRuntimeFolder) {
  SmallGame game("game_export");
  game.folder.Write("words.txt", "words");
  std::ofstream(game.engine / "newer.txt") << "not what the runtime knows";
  GameInfo info;
  info.name = "My: Game";

  const std::filesystem::path runtime =
      game.folder.root.parent_path() / "runtime";
  const auto write = [](const std::filesystem::path& path) {
    std::filesystem::create_directories(path.parent_path());
    std::ofstream(path) << "content";
  };
  GameExportOptions options{.runtime_dir = runtime};
  EXPECT_TRUE(!ExportGame(info, game.exported, options));
  write(runtime / "mono/lib/mono/4.5/mscorlib.dll");
  // Has the tools for development, so nobody gets it by accident.
  write(runtime / "wiesel-runtime.exe");
  auto refused = ExportGame(info, game.exported, options);
  EXPECT_TRUE(!refused && refused.error().contains("wiesel-player"));
  std::filesystem::remove_all(runtime / "mono");
  std::ofstream(runtime / "wiesel-player.exe") << "player";
  // Without Mono.
  EXPECT_TRUE(!ExportGame(info, game.exported, options));
  EXPECT_TRUE(!std::filesystem::exists(game.exported));
  write(runtime / "mono/lib/mono/4.5/mscorlib.dll");
  write(runtime / "libssl-3-x64.dll");
  // Left behind by a game that ran here.
  write(runtime / "App.dll");

  // A bundle, with the engine its runtime was built with.
  write(runtime / "Core.dll");
  write(runtime / "wiesel-editor.exe");
  const std::filesystem::path packed = runtime.parent_path() / "packed";
  write(packed / "shader.txt");
  auto files = Wpak::CollectFiles(packed);
  EXPECT_TRUE(Wpak::WriteArchive(runtime, *files, "engine://", 1).has_value());
  EXPECT_TRUE(Wpak::WriteArchive(runtime, *files, "editor://", 2).has_value());

  auto summary = ExportGame(info, game.exported, options);
  EXPECT_TRUE(summary && summary->files == 1);
  std::set<std::string> names;
  for (const auto& entry :
       std::filesystem::recursive_directory_iterator(game.exported)) {
    if (entry.is_regular_file()) {
      names.insert(entry.path()
                       .lexically_relative(game.exported)
                       .generic_string());
    }
  }
  const std::set<std::string> expected = {
      "Core.dll",         "My_ Game.exe",  "gameinfo.wgame",
      "libssl-3-x64.dll", "pak_01.wpak",   "mono/lib/mono/4.5/mscorlib.dll",
      "pak_engine_pak_01.wpak"};
  EXPECT_TRUE(names == expected);
  const auto shipped = [&game] {
    std::string content;
    std::ifstream(game.exported / "My_ Game.exe") >> content;
    return content;
  };
  EXPECT_TRUE(shipped() == "player");
  options.dev_tools = true;
  EXPECT_TRUE(ExportGame(info, game.exported, options).has_value());
  EXPECT_TRUE(shipped() == "content");

  // The program and Mono of a phone are in its app.
  options.platform = "toaster";
  EXPECT_TRUE(!ExportGame(info, game.exported, options));
  options.platform = PlatformProfile::kMobile;
  std::filesystem::remove_all(game.exported);
  EXPECT_TRUE(ExportGame(info, game.exported, options).has_value());
  EXPECT_TRUE(!std::filesystem::exists(game.exported / "My_ Game.exe"));
  EXPECT_TRUE(!std::filesystem::exists(game.exported / "mono"));
  EXPECT_TRUE(GameInfo::Load(game.exported / "gameinfo.wgame")->platform ==
              "mobile");

  game.Play();
  EXPECT_TRUE(Engine::vfs()->FileExists("app://words.txt"));
  EXPECT_TRUE(Engine::vfs()->FileExists("engine://shader.txt"));
  EXPECT_TRUE(!Engine::vfs()->FileExists("engine://newer.txt"));
}

// As Mono writes it, made on a processor from AMD.
WIESEL_TEST(MachineCodeOfScriptsRunsOnOtherProcessors) {
  const auto file = [](const std::string& features) {
    return "mono_aot_file_info:\n\t.globl mono_aot_file_info\n"
           "\t.long 172,0\n\t.balign 8\n\t.quad plt\n\t.quad 0\n"
           "\t.long 4250,44784,1348,2205,101,32,391211519," +
           features + "\n\t.long 199227,128,8\n";
  };
  std::string assembly = file("127");
  EXPECT_TRUE(AllowOtherProcessors(assembly));
  EXPECT_TRUE(assembly == file("63"));
  // What is not understood is left alone.
  for (const std::string& strange : {file("4096"), file("3"), file("x"),
                                     std::string("mono_aot_file_info:\n"),
                                     std::string()}) {
    assembly = strange;
    EXPECT_TRUE(!AllowOtherProcessors(assembly));
    EXPECT_TRUE(assembly == strange);
  }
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
