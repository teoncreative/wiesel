
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "game/w_compatibility.h"

#include "w_test.h"

using namespace wiesel;

namespace {

struct Assets {
  Assets() {
    std::filesystem::remove_all(root);
    Write("scripts/rules/Run.cs", "class Run {\n}\n");
    Write("scripts/rules/deep/Foe.cs", "class Foe {}\n");
    Write("scripts/Hud.cs", "class Hud {}\n");
  }

  ~Assets() { std::filesystem::remove_all(root); }

  void Write(const std::string& path, const std::string& content) {
    std::filesystem::create_directories((root / path).parent_path());
    std::ofstream(root / path, std::ios::binary) << content;
  }

  std::string Hash(std::vector<std::string> paths) {
    return HashCompatibility(root, paths);
  }

  std::filesystem::path root =
      std::filesystem::temp_directory_path() / "wiesel_compatibility";
};

}  // namespace

WIESEL_TEST(CompatibilityFollowsTheNamedFilesOnly) {
  Assets assets;
  const std::string rules = assets.Hash({"scripts/rules"});
  // The same on every system, or players could not meet across them.
  EXPECT_TRUE(rules == "56e5fd047324");
  EXPECT_TRUE(assets.Hash({}).empty());
  EXPECT_TRUE(assets.Hash({"scripts/none"}).empty());

  // Neither line endings nor .meta files nor other scripts count, nor how the
  // list is written.
  assets.Write("scripts/rules/Run.cs", "class Run {\r\n}\r\n");
  assets.Write("scripts/rules/Run.cs.meta", "{}");
  assets.Write("scripts/Hud.cs", "class Hud { int x; }\n");
  EXPECT_TRUE(assets.Hash({"scripts/rules"}) == rules);
  EXPECT_TRUE(assets.Hash({"scripts/rules/"}) == rules);
  EXPECT_TRUE(assets.Hash({"scripts/rules/deep", "scripts/rules/Run.cs"}) ==
              rules);
  EXPECT_TRUE(assets.Hash({"scripts/rules", "scripts/rules/Run.cs"}) == rules);

  EXPECT_TRUE(assets.Hash({"scripts"}) != rules);
  assets.Write("scripts/rules/deep/Foe.cs", "class Foe { int x; }\n");
  const std::string changed = assets.Hash({"scripts/rules"});
  EXPECT_TRUE(changed != rules);
  std::filesystem::rename(assets.root / "scripts/rules/deep/Foe.cs",
                          assets.root / "scripts/rules/deep/Fox.cs");
  EXPECT_TRUE(assets.Hash({"scripts/rules"}) != changed);
}
