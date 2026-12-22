//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "w_matchmaking_export.h"

#include <urkern/platform.h>

#include <fstream>
#include <stdexcept>

namespace wiesel::editor {

namespace {

namespace fs = std::filesystem;

std::string Read(const fs::path& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    throw std::runtime_error(path.string() + " cannot be read");
  }
  return {std::istreambuf_iterator<char>(file), {}};
}

void Write(const fs::path& path, const std::string& text) {
  fs::create_directories(path.parent_path());
  // binary, so a server exported on Windows still has Unix line ends
  std::ofstream file(path, std::ios::binary | std::ios::trunc);
  file << text;
  file.flush();
  if (!file) {
    throw std::runtime_error(path.string() + " cannot be written");
  }
}

// Git on Windows may have turned them.
std::string WithUnixLines(std::string text) {
  std::erase(text, '\r');
  return text;
}

void Replace(std::string& text, const std::string& from,
             const std::string& to) {
  size_t at = 0;
  while ((at = text.find(from, at)) != std::string::npos) {
    text.replace(at, from.size(), to);
    at += to.size();
  }
}

// One line of a settings file.
void SetSetting(std::string& settings, const std::string& name,
                const std::string& value) {
  size_t at =
      settings.starts_with(name + "=") ? 0 : settings.find("\n" + name + "=");
  if (at == std::string::npos) {
    settings += name + "=" + value + "\n";
    return;
  }
  at = settings.find('=', at) + 1;
  settings.replace(at, settings.find('\n', at) - at, value);
}

}  // namespace

fs::path FindZmustr() {
  for (const fs::path& path : {urkern::GetExecutableDirectory() / "zmustr",
                               fs::path(WIESEL_ZMUSTR_DIR)}) {
    if (fs::exists(path / "deploy" / "start.sh")) {
      return path;
    }
  }
  return {};
}

bool ExportMatchmakingServer(const MatchmakingSettings& config,
                             const fs::path& zmustr, const fs::path& folder,
                             std::string& error) {
  if (std::vector<std::string> mistakes = config.Check(); !mistakes.empty()) {
    error = mistakes.front();
    return false;
  }
  try {
    fs::path deploy = zmustr / "deploy";
    for (const char* name :
         {"docker-compose.yml", "Caddyfile", "service.toml", "start.sh"}) {
      Write(folder / name, WithUnixLines(Read(deploy / name)));
    }
    fs::permissions(
        folder / "start.sh",
        fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec,
        fs::perm_options::add);

    std::string readme = WithUnixLines(Read(deploy / "README.md"));
    Replace(readme, "https://DOMAIN", config.endpoint());
    Write(folder / "README.md", readme);

    std::string settings = WithUnixLines(Read(deploy / "settings.env"));
    SetSetting(settings, "DOMAIN", config.domain());
    SetSetting(settings, "ZMUSTR_SOURCE", "./zmustr");
    Write(folder / "settings.env", settings);
    Write(folder / "games" / (config.game() + ".json"),
          config.rules.dump(2) + "\n");

    // the service itself, without files an older version left
    fs::path source = folder / "zmustr";
    for (const char* name : {"src", "migrations"}) {
      fs::remove_all(source / name);
      fs::create_directories(source / name);
      fs::copy(zmustr / name, source / name, fs::copy_options::recursive);
    }
    for (const char* name : {"Cargo.toml", "Cargo.lock", "Dockerfile",
                             ".dockerignore", "LICENSE"}) {
      fs::copy_file(zmustr / name, source / name,
                    fs::copy_options::overwrite_existing);
    }
  } catch (const std::exception& problem) {
    error = problem.what();
    return false;
  }
  return true;
}

}  // namespace wiesel::editor
