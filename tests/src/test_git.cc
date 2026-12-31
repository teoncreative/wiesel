
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "util/w_git.h"

#include <fstream>

#include "mono_compiler.h"
#include "w_test.h"

using namespace wiesel;

// The commit of a project in a repository, with and without changes.
WIESEL_TEST(GitCommitTellsOfChanges) {
  const std::filesystem::path root =
      std::filesystem::temp_directory_path() / "wiesel git's test";
  std::filesystem::remove_all(root);
  std::filesystem::create_directories(root / "game");
  std::filesystem::create_directories(root / "other");
  EXPECT_TRUE(FindGitCommit(root / "nowhere").empty());
  auto git = [&root](const std::string& arguments) {
    return RunCommand("git -C \"" + root.string() +
                      "\" -c user.name=test -c user.email=test@localhost "
                      "-c commit.gpgsign=false -c core.hooksPath=none " +
                      arguments)
               .exit_code == 0;
  };
  auto write = [&root](const char* file, const char* content) {
    std::ofstream(root / file) << content;
  };
  // Not every computer has it.
  if (git("init -q")) {
    EXPECT_TRUE(FindGitCommit(root / "game").empty());
    write("game/a.cs", "a");
    write("other/b.cs", "b");
    EXPECT_TRUE(git("add .") && git("commit -q -m first"));
    const std::string commit = FindGitCommit(root / "game");
    EXPECT_TRUE(commit.size() >= 4 && commit.back() != '+');
    // Somebody else's changes in the same repository are not its own.
    write("other/b.cs", "c");
    EXPECT_TRUE(FindGitCommit(root / "game") == commit);
    write("game/new.cs", "n");
    EXPECT_TRUE(FindGitCommit(root / "game") == commit + "+");
    std::filesystem::remove(root / "game/new.cs");
    // What the engine makes there is nobody's change.
    EXPECT_TRUE(CreateGeneratedFolder(root / "game/out"));
    write("game/out/App.dll", "x");
    EXPECT_TRUE(FindGitCommit(root / "game") == commit);
    write("game/a.cs", "b");
    EXPECT_TRUE(FindGitCommit(root / "game") == commit + "+");
  }
  std::filesystem::remove_all(root);
}
