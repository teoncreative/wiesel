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

#include <expected>
#include <filesystem>
#include <string>

namespace wiesel {

// The scripts of a game in a form that is hard to read: machine code, and an
// App.dll that has nothing but the types behind it, with meaningless names.
struct ProtectedScripts {
  std::filesystem::path app;
  // Goes next to App.dll. Without it the scripts do not run.
  std::filesystem::path machine_code;
  // Which name became which, to read the crash logs of players.
  std::filesystem::path names;
  // Tells apart the names of several exports, a game logs it when it starts.
  std::string build;
};

// Makes them from the App.dll in `build_dir`, which has its Core.dll next to
// it, for `executable` in a runtime folder. Mono's own compiler does it, the one
// of the runtime's system, so a game for Windows needs wine on other systems.
// clang and a linker are needed as well. Returns what went wrong otherwise,
// scripts that are only partly protected count as that.
std::expected<ProtectedScripts, std::string> ProtectScripts(
    const std::filesystem::path& build_dir,
    const std::filesystem::path& executable);

// Takes the processor features only some vendors have out of what machine
// code from Mono asks for, given as assembly. It lists all of the computer it
// was made on, whether it uses them or not, and Mono refuses it elsewhere.
// False when the list is not where it should be.
bool AllowOtherProcessors(std::string& assembly);

// What Mono looks for next to an assembly: its name and this.
// Here and not in the source file, which exported games are linked without.
#ifdef _WIN32
inline constexpr const char* kMachineCodeExtension = ".dll";
#else
inline constexpr const char* kMachineCodeExtension = ".so";
#endif

}  // namespace wiesel
