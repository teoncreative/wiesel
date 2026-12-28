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
