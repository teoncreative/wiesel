//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include <filesystem>
#include <fstream>

#include "asset/w_asset_links.h"
#include "networking/w_replication_packets.h"
#include "script/w_asset_catalog.h"
#include "util/w_vfs.h"
#include "w_test.h"

using namespace wiesel;
using Kind = AssetLinks::Kind;

namespace {

const AssetHandle kFirst =
    AssetHandle::FromString("11111111-2222-4333-8444-555555555555");
const AssetHandle kSecond =
    AssetHandle::FromString("66666666-7777-4888-9999-aaaaaaaaaaaa");

void WriteText(const std::filesystem::path& path, const std::string& text) {
  std::filesystem::create_directories(path.parent_path());
  std::ofstream(path) << text;
}

bool Has(const std::string& text, const std::string& part) {
  return text.find(part) != std::string::npos;
}

// A mounted folder of its own that is gone after the test.
struct AssetFolder {
  explicit AssetFolder(const char* name) {
    root = std::filesystem::temp_directory_path() / "wiesel_assets" / name;
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);
    vfs.Mount("app://", root);
  }

  ~AssetFolder() { std::filesystem::remove_all(root); }

  std::filesystem::path root;
  VirtualFileSystem vfs;
};

}  // namespace

WIESEL_TEST(AssetLinksComeFromTheMeta) {
  AssetLinks links(nlohmann::json{
      {"handle", kSecond.ToString()},
      {"materials", {{"alloy", kFirst.ToString()}, {"broken", "no id"}}},
      {"textures", "not a list"},
  });
  EXPECT_TRUE(links.Find(Kind::kMaterial, "alloy") == kFirst);
  EXPECT_TRUE(!links.Find(Kind::kMaterial, "broken").IsValid());
  // The same name in another section is another thing.
  EXPECT_TRUE(!links.Find(Kind::kClip, "alloy").IsValid());
}

WIESEL_TEST(AssetLinksKeepTheRestOfTheMeta) {
  nlohmann::json meta = {
      {"handle", kSecond.ToString()},
      {"properties", {{"wrap", 1}}},
      {"materials", {{"alloy", kFirst.ToString()}}},
  };
  AssetLinks links(meta);
  links.Set(Kind::kMaterial, "glass", kSecond);
  links.Set(Kind::kEmbedded, "texture_0", kFirst);
  EXPECT_TRUE(links.Find(Kind::kMaterial, "glass") == kSecond);

  // Somebody else wrote to the file since it was read.
  meta["properties"]["wrap"] = 2;
  links.MergeInto(meta);
  EXPECT_TRUE(meta["properties"]["wrap"] == 2);
  EXPECT_TRUE(meta["materials"]["alloy"] == kFirst.ToString());
  EXPECT_TRUE(meta["materials"]["glass"] == kSecond.ToString());
  EXPECT_TRUE(meta["embedded"]["texture_0"] == kFirst.ToString());
  EXPECT_TRUE(!meta.contains("clips"));
}

WIESEL_TEST(RelativeAssetNamesResolveToTheListedPath) {
  auto resolve = [](const char* name) {
    return VirtualFileSystem::ResolveRelative("app://models/gun", name);
  };
  EXPECT_TRUE(resolve("skin.png") == "app://models/gun/skin.png");
  EXPECT_TRUE(resolve("../../textures/skin.png") == "app://textures/skin.png");
  EXPECT_TRUE(resolve("..\\skins\\.\\a.png") == "app://models/skins/a.png");
  EXPECT_TRUE(resolve("../../../secret.png").empty());
}

WIESEL_TEST(RenamedAssetKeepsItsMeta) {
  AssetFolder folder("rename");
  WriteText(folder.root / "a.wav", "sound");
  WriteText(folder.root / "a.wav.meta", "{}");
  std::filesystem::create_directories(folder.root / "sounds");

  EXPECT_TRUE(folder.vfs.RenameFile("app://a.wav", "app://sounds/b.wav"));
  EXPECT_TRUE(folder.vfs.FileExists("app://sounds/b.wav"));
  EXPECT_TRUE(folder.vfs.FileExists("app://sounds/b.wav.meta"));
  EXPECT_TRUE(!folder.vfs.FileExists("app://a.wav.meta"));
}

WIESEL_TEST(CopiedFolderGetsHandlesOfItsOwn) {
  AssetFolder folder("copy");
  WriteText(folder.root / "set/deep/a.wav", "sound");
  WriteText(folder.root / "set/deep/a.wav.meta", "{}");

  EXPECT_TRUE(folder.vfs.CopyDirectory("app://set", "app://set_copy"));
  EXPECT_TRUE(folder.vfs.FileExists("app://set_copy/deep/a.wav"));
  EXPECT_TRUE(!folder.vfs.FileExists("app://set_copy/deep/a.wav.meta"));
  EXPECT_TRUE(folder.vfs.FileExists("app://set/deep/a.wav.meta"));
}

WIESEL_TEST(AssetCatalogNamesFoldersAndAssets) {
  std::string source = GenerateAssetCatalog({
      {"audio/boss_roar_0.wav", AssetType::Audio, kFirst},
      {"scenes/2nd level.wscene", AssetType::Scene, kSecond},
      {"readme.txt", AssetType::Text, kSecond},
      {"textures/skin.png", AssetType::Texture, kFirst},
  });
  EXPECT_TRUE(Has(source, "public static class Assets\n"));
  EXPECT_TRUE(Has(source, "    public static class Audio\n"));
  EXPECT_TRUE(Has(source,
                  "        public static readonly AudioClip BossRoar0 = new "
                  "AudioClip { Handle = \"" +
                      kFirst.ToString() + "\" };\n"));
  EXPECT_TRUE(Has(source, "SceneAsset _2ndLevel = "));
  EXPECT_TRUE(Has(source, "    public static readonly TextAsset Readme = "));
  // Scripts have no type for a texture.
  EXPECT_TRUE(!Has(source, "Skin"));
}

WIESEL_TEST(AssetCatalogNamesDoNotClash) {
  std::string source = GenerateAssetCatalog({
      {"props/gun.glb", AssetType::Model, kFirst},
      {"props/gun.wprefab", AssetType::Prefab, kSecond},
      {"props/a-b.wav", AssetType::Audio, kFirst},
      {"props/a_b.wav", AssetType::Audio, kSecond},
      // Neither the class it is in nor a folder next to it.
      {"props/props.wprefab", AssetType::Prefab, kFirst},
      {"props/old.wmat", AssetType::Material, kFirst},
      {"props/old/x.wmat", AssetType::Material, kFirst},
  });
  EXPECT_TRUE(Has(source, " Model GunModel = "));
  EXPECT_TRUE(Has(source, " Prefab GunPrefab = "));
  EXPECT_TRUE(Has(source, " AudioClip ABAudioClip = "));
  EXPECT_TRUE(Has(source, " AudioClip ABAudioClip_2 = "));
  EXPECT_TRUE(Has(source, " Prefab PropsPrefab = "));
  EXPECT_TRUE(Has(source, " class Old\n"));
  EXPECT_TRUE(Has(source, " Material OldMaterial = "));
}

WIESEL_TEST(AssetCatalogDoesNotDependOnTheOrder) {
  AssetCatalogEntry a = {"x/a.wav", AssetType::Audio, kFirst};
  AssetCatalogEntry b = {"b.wav", AssetType::Audio, kSecond};
  EXPECT_TRUE(GenerateAssetCatalog({a, b}) == GenerateAssetCatalog({b, a}));
}

WIESEL_TEST(SceneLoadPacketKeepsBothScenes) {
  auto packet = std::make_shared<SceneLoadPacket>();
  packet->scene = kFirst;
  packet->loading_scene = kSecond;
  packet->load_mode = 1;

  SceneLoadPacketSerializer serializer;
  auto buffer = serializer.SerializeTyped(packet,
                                          std::make_shared<znet::Buffer>());
  auto read = serializer.DeserializeTyped(buffer);
  EXPECT_TRUE(read->scene == kFirst);
  EXPECT_TRUE(read->loading_scene == kSecond);
  EXPECT_TRUE(read->load_mode == 1);
}
