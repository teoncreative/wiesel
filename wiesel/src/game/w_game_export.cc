//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "game/w_game_export.h"

#include <urkern/platform.h>

#include "script/w_scriptmanager.h"
#include "util/w_vfs.h"
#include "w_engine.h"

namespace wiesel {

namespace {

namespace fs = std::filesystem;

constexpr const char* kMonoFolder = "mono";
constexpr const char* kCoreDll = "Core.dll";
constexpr const char* kAppDll = "App.dll";

fs::path FindExecutable(const fs::path& dir) {
  for (const char* name : {"wiesel-runtime.exe", "wiesel-runtime"}) {
    if (fs::is_regular_file(dir / name)) {
      return dir / name;
    }
  }
  return {};
}

// What a runtime directory has for a game.
struct RuntimeFiles {
  fs::path executable;
  std::vector<fs::path> libraries;
  // Only a bundle has these, along with the Core.dll they were packed with.
  std::vector<fs::path> engine_archives;
};

bool IsEngineArchive(const fs::path& path) {
  std::expected<Wpak::Archive, Wpak::Error> archive = Wpak::LoadArchive(path);
  return archive && !archive->entries.empty() &&
         archive->entries.begin()->first.starts_with("engine://");
}

std::expected<RuntimeFiles, std::string> FindRuntimeFiles(const fs::path& dir) {
  RuntimeFiles files;
  files.executable = FindExecutable(dir);
  if (files.executable.empty()) {
    return std::unexpected("There is no wiesel-runtime in '" + dir.string() +
                           "'");
  }
  if (!fs::is_directory(dir / kMonoFolder)) {
    return std::unexpected("There is no Mono next to " +
                           files.executable.string());
  }
  for (const fs::directory_entry& entry : fs::directory_iterator(dir)) {
    const std::string name = entry.path().filename().string();
    if (name.ends_with(".wpak")) {
      if (IsEngineArchive(entry.path())) {
        files.engine_archives.push_back(entry.path());
      }
    } else if ((name.ends_with(".dll") && name != kCoreDll &&
                name != kAppDll) ||
               name.find(".so.") != std::string::npos) {
      files.libraries.push_back(entry.path());
    }
  }
  return files;
}

void CopyInto(const fs::path& dir, const fs::path& path) {
  fs::copy(path, dir / path.filename(),
           fs::copy_options::recursive | fs::copy_options::overwrite_existing);
}

// Compiles in the folder next to the assets that the editor uses as well.
std::optional<std::string> ExportScripts(const fs::path& export_dir,
                                         const fs::path& bundled_core) {
  const std::optional<fs::path> assets =
      Engine::vfs()->GetPhysicalPath("app://");
  if (!assets) {
    return "There is no folder behind app://";
  }
  const fs::path build_dir = fs::canonical(*assets).parent_path() / "out";
  fs::create_directories(build_dir);
  // One from before would pass for the result if the game has no scripts now.
  fs::remove(build_dir / kAppDll);
  if (!bundled_core.empty()) {
    CopyInto(build_dir, bundled_core);
  }
  const CompileResult result =
      ScriptManager::BuildForExport(build_dir, bundled_core.empty());
  if (!result.success) {
    return "The scripts do not compile:\n" + result.output;
  }
  for (const char* name : {kCoreDll, kAppDll}) {
    if (fs::exists(build_dir / name)) {
      CopyInto(export_dir, build_dir / name);
    }
  }
  return std::nullopt;
}

std::expected<AssetExportSummary, std::string> Export(
    const GameInfo& info, const fs::path& export_dir,
    const fs::path& runtime_dir) {
  std::expected<RuntimeFiles, std::string> runtime =
      FindRuntimeFiles(runtime_dir);
  if (!runtime) {
    return std::unexpected(runtime.error());
  }
  const bool is_bundle = !runtime->engine_archives.empty();

  fs::create_directories(export_dir);
  if (std::optional<std::string> problem = ExportScripts(
          export_dir, is_bundle ? runtime_dir / kCoreDll : fs::path())) {
    return std::unexpected(*problem);
  }

  std::expected<AssetExportSummary, std::string> assets =
      ExportAssets(export_dir, !is_bundle);
  if (!assets) {
    return assets;
  }
  for (const fs::path& archive : runtime->engine_archives) {
    // Named so that the next export removes it with the others.
    fs::copy_file(archive,
                  export_dir / ("pak_engine_" + archive.filename().string()),
                  fs::copy_options::overwrite_existing);
  }

  for (const fs::path& library : runtime->libraries) {
    CopyInto(export_dir, library);
  }
  CopyInto(export_dir, runtime_dir / kMonoFolder);
  fs::copy_file(runtime->executable,
                export_dir / (info.DataDirectoryName() +
                              runtime->executable.extension().string()),
                fs::copy_options::overwrite_existing);

  GameInfo exported_info = info;
  exported_info.search_paths = {"."};
  if (!exported_info.Save(export_dir / "gameinfo.wgame")) {
    return std::unexpected("Could not write gameinfo.wgame");
  }
  return assets;
}

}  // namespace

std::expected<AssetExportSummary, std::string> ExportGame(
    const GameInfo& info, const fs::path& export_dir,
    const fs::path& runtime_dir) {
  try {
    return Export(info, export_dir, runtime_dir);
  } catch (const fs::filesystem_error& e) {
    return std::unexpected(e.what());
  }
}

fs::path FindRuntimeDirectory() {
  const fs::path exe_dir = urkern::GetExecutableDirectory();
  // Next to the program in a bundle, in a folder of its own in a build tree.
  // Visual Studio adds one more for the configuration.
  for (const fs::path& dir :
       {exe_dir, exe_dir.parent_path() / "runtime",
        exe_dir.parent_path().parent_path() / "runtime" /
            exe_dir.filename()}) {
    if (!FindExecutable(dir).empty()) {
      return dir;
    }
  }
  return {};
}

}  // namespace wiesel
