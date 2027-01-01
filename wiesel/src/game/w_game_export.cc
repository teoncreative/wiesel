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

#include "game/w_script_protection.h"
#include "script/w_scriptmanager.h"
#include "util/w_git.h"
#include "util/w_vfs.h"
#include "w_engine.h"

namespace wiesel {

namespace {

namespace fs = std::filesystem;

constexpr const char* kMonoFolder = "mono";
constexpr const char* kCoreDll = "Core.dll";
constexpr const char* kAppDll = "App.dll";

constexpr const char* kPlayer = "wiesel-player";
constexpr const char* kDevRuntime = "wiesel-runtime";

fs::path FindExecutable(const fs::path& dir, const std::string& name) {
  for (const std::string& file : {name + ".exe", name}) {
    if (fs::is_regular_file(dir / file)) {
      return dir / file;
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

std::expected<RuntimeFiles, std::string> FindRuntimeFiles(const fs::path& dir,
                                                          bool dev_tools) {
  RuntimeFiles files;
  const std::string name = dev_tools ? kDevRuntime : kPlayer;
  files.executable = FindExecutable(dir, name);
  if (files.executable.empty()) {
    return std::unexpected("There is no " + name + " in '" + dir.string() +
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

// Puts the protected form of the App.dll in `build_dir` into the export and
// the table of its names next to that, where nobody ships it by mistake.
std::optional<std::string> ExportProtectedApp(const fs::path& export_dir,
                                              const fs::path& build_dir,
                                              const fs::path& executable) {
  std::expected<ProtectedScripts, std::string> scripts =
      ProtectScripts(build_dir, executable);
  if (!scripts) {
    return scripts.error() +
           "\nThe game was not exported. Turn off the protection of scripts "
           "(--export-plain-scripts) to export them readable.";
  }
  CopyInto(export_dir, scripts->app);
  CopyInto(export_dir, scripts->machine_code);
  const fs::path game = fs::weakly_canonical(export_dir);
  const fs::path names =
      game.parent_path() / (game.filename().string() + " names " +
                            scripts->build + ".txt");
  fs::copy_file(scripts->names, names, fs::copy_options::overwrite_existing);
  LOG_INFO("Protected the scripts, the names to read crash logs are in {}",
           names.string());
  // What to look at, after the line that says which build it is.
  std::ifstream table(names);
  std::string line;
  std::getline(table, line);
  while (std::getline(table, line) && line.starts_with("# ")) {
    LOG_WARN("Scripts: {}", line.substr(2));
  }
  return std::nullopt;
}

// Compiles in the folder next to the assets that the editor uses as well.
std::optional<std::string> ExportScripts(const fs::path& export_dir,
                                         const fs::path& executable,
                                         const fs::path& bundled_core,
                                         bool protect) {
  const std::optional<fs::path> assets =
      Engine::vfs()->GetPhysicalPath("app://");
  if (!assets) {
    return "There is no folder behind app://";
  }
  const fs::path build_dir = fs::canonical(*assets).parent_path() / "out";
  if (!CreateGeneratedFolder(build_dir)) {
    return "There is no writing to " + build_dir.string();
  }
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
  // From an export before
  for (const char* name : {"App.dll", "App.dll.dll", "App.dll.so"}) {
    fs::remove(export_dir / name);
  }
  if (fs::exists(build_dir / kCoreDll)) {
    CopyInto(export_dir, build_dir / kCoreDll);
  }
  if (!fs::exists(build_dir / kAppDll)) {
    return std::nullopt;
  }
  if (protect) {
    return ExportProtectedApp(export_dir, build_dir, executable);
  }
  CopyInto(export_dir, build_dir / kAppDll);
  return std::nullopt;
}

std::expected<AssetExportSummary, std::string> Export(
    const GameInfo& info, const fs::path& export_dir,
    const GameExportOptions& options) {
  const fs::path& runtime_dir = options.runtime_dir;
  const PlatformProfile profile = info.FindPlatform(options.platform);
  const bool is_app = options.platform == PlatformProfile::kMobile;
  if (!options.platform.empty() && !is_app &&
      !info.platforms.contains(options.platform)) {
    return std::unexpected("There is no platform '" + options.platform + "'");
  }
  std::expected<RuntimeFiles, std::string> runtime =
      FindRuntimeFiles(runtime_dir, options.dev_tools);
  if (!runtime) {
    return std::unexpected(runtime.error());
  }
  const bool is_bundle = !runtime->engine_archives.empty();

  fs::create_directories(export_dir);
  if (std::optional<std::string> problem = ExportScripts(
          export_dir, runtime->executable,
          is_bundle ? runtime_dir / kCoreDll : fs::path(),
          options.protect_scripts && !is_app)) {
    return std::unexpected(*problem);
  }

  std::expected<AssetExportSummary, std::string> assets =
      ExportAssets(export_dir, !is_bundle, profile);
  if (!assets) {
    return assets;
  }
  for (const fs::path& archive : runtime->engine_archives) {
    // Named so that the next export removes it with the others.
    fs::copy_file(archive,
                  export_dir / ("pak_engine_" + archive.filename().string()),
                  fs::copy_options::overwrite_existing);
  }

  if (!is_app) {
    for (const fs::path& library : runtime->libraries) {
      CopyInto(export_dir, library);
    }
    CopyInto(export_dir, runtime_dir / kMonoFolder);
    fs::copy_file(runtime->executable,
                  export_dir / (info.DataDirectoryName() +
                                runtime->executable.extension().string()),
                  fs::copy_options::overwrite_existing);
  }

  GameInfo exported_info = info;
  exported_info.search_paths = {"."};
  exported_info.platforms.clear();
  if (!options.platform.empty()) {
    exported_info.platform = options.platform;
    exported_info.platforms.emplace(options.platform, profile);
  }
  exported_info.source = ScriptManager::FindGameSource(info.compatibility);
  if (!exported_info.Save(export_dir / "gameinfo.wgame")) {
    return std::unexpected("Could not write gameinfo.wgame");
  }
  return assets;
}

}  // namespace

std::expected<AssetExportSummary, std::string> ExportGame(
    const GameInfo& info, const fs::path& export_dir,
    const GameExportOptions& options) {
  try {
    return Export(info, export_dir, options);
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
    if (!FindExecutable(dir, kDevRuntime).empty()) {
      return dir;
    }
  }
  return {};
}

}  // namespace wiesel
