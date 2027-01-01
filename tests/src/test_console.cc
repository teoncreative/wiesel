
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "util/w_command.h"

#include "util/w_logger.h"
#include "w_test.h"

using namespace wiesel;

WIESEL_TEST(HostCommandsAreRefusedForGuests) {
  DeveloperConsole console;
  int host_runs = 0;
  int own_runs = 0;
  console.Register(
      "speed", "", {}, [&](const CommandContext&) { host_runs++; },
      kCommandHostOnly);
  console.Register("max_fps", "", [&](const CommandContext&) { own_runs++; });
  auto last = [&console] {
    ConsoleLine line;
    console.ReadLog([&line](const auto& log) { line = log.back(); });
    return line;
  };

  // Alone, before anybody told the console about others.
  console.Execute("speed");
  EXPECT_TRUE(host_runs == 1);

  bool guest = true;
  console.SetGuestCheck([&guest] { return guest; });
  console.Execute("speed");
  EXPECT_TRUE(host_runs == 1);
  EXPECT_TRUE(last().level == ConsoleLogLevel::Error);
  EXPECT_TRUE(last().text.contains("host"));
  console.Execute("max_fps");
  EXPECT_TRUE(own_runs == 1);

  guest = false;
  console.Execute("speed");
  EXPECT_TRUE(host_runs == 2);
}

WIESEL_TEST(CheatsNeedTheSwitchOfTheHost) {
  DeveloperConsole console;
  int runs = 0;
  bool guest = false;
  console.SetGuestCheck([&guest] { return guest; });
  console.Register(
      "fly", "", {}, [&runs](const CommandContext&) { runs++; }, kCommandCheat);
  console.Execute("fly");
  EXPECT_TRUE(runs == 0 && !console.cheats_used());
  console.Execute("ws_cheats");
  console.Execute("fly");
  EXPECT_TRUE(runs == 1 && console.cheats());

  // Off again, but it was on.
  console.Execute("ws_cheats 0");
  console.Execute("fly");
  EXPECT_TRUE(runs == 1 && !console.cheats() && console.cheats_used());
  console.ResetCheats();
  EXPECT_TRUE(!console.cheats_used());

  // A guest cannot turn them on, but use them while the host has them on.
  guest = true;
  console.Execute("ws_cheats");
  console.Execute("fly");
  EXPECT_TRUE(runs == 1 && !console.cheats());
  console.SetCheats(true);
  console.Execute("fly");
  EXPECT_TRUE(runs == 2);
}

WIESEL_TEST(CommandsAreFoundInAnyCase) {
  DeveloperConsole console;
  int runs = 0;
  std::string word;
  console.Register("Profiler_Dim", "",
                   Params::Make(Params::String("word", "")),
                   [&](const CommandContext& ctx) {
                     runs++;
                     word = ctx.String("word");
                   });
  console.Execute("profiler_dim");
  console.Execute("PROFILER_DIM Big");
  EXPECT_TRUE(runs == 2);
  EXPECT_TRUE(word == "Big");

  // What the i key types on a Turkish keyboard in capitals, and the key next
  // to it.
  console.Execute("PROF\xC4\xB0LER_D\xC4\xB0M");
  console.Execute("prof\xC4\xB1ler_dim");
  EXPECT_TRUE(runs == 4);
  // Other letters stay what they are.
  console.Execute("prof\xC4\x9Fler_dim");
  console.Execute("profiler_di\xC4");
  EXPECT_TRUE(runs == 4);

  EXPECT_TRUE(console.Find("PROFILER_DIM")->name == "Profiler_Dim");
  console.Unregister("profiler_DIM");
  EXPECT_TRUE(console.Find("Profiler_Dim") == nullptr);
}

WIESEL_TEST(ConsoleForgetsOldLines) {
  DeveloperConsole console;
  for (size_t i = 0; i < DeveloperConsole::kMaxLines + 1; i++) {
    console.LogInfo(std::to_string(i));
  }
  console.ReadLog([](const std::vector<ConsoleLine>& log) {
    EXPECT_TRUE(log.size() <= DeveloperConsole::kMaxLines);
    EXPECT_TRUE(log.size() > DeveloperConsole::kMaxLines / 2);
    EXPECT_TRUE(log.back().text ==
                std::to_string(DeveloperConsole::kMaxLines));
  });
}

WIESEL_TEST(LogsOfTheLastStartsAreKept) {
  const std::filesystem::path folder =
      std::filesystem::temp_directory_path() / "wiesel_old_logs";
  std::filesystem::remove_all(folder);
  std::filesystem::create_directories(folder);
  const auto read = [&folder](const char* name) {
    std::string content;
    std::ifstream(folder / name) >> content;
    return content;
  };
  for (int start = 1; start <= 8; start++) {
    Logger::KeepOldFiles(folder / "x.log");
    std::ofstream(folder / "x.log") << start;
  }
  EXPECT_TRUE(read("x.log") == "8" && read("x.1.log") == "7");
  EXPECT_TRUE(read("x.5.log") == "3");
  EXPECT_TRUE(!std::filesystem::exists(folder / "x.6.log"));
  std::filesystem::remove_all(folder);
}
