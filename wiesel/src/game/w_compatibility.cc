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

#include "util/w_logger.h"
#include "util/w_utils.h"

namespace wiesel {

namespace fs = std::filesystem;

static std::string ReadWithoutReturns(const fs::path& path) {
  std::ifstream file(path, std::ios::binary);
  std::string content((std::istreambuf_iterator<char>(file)), {});
  std::erase(content, '\r');
  return content;
}

std::string HashCompatibility(const fs::path& assets,
                              std::span<const std::string> paths) {
  // Sorted by path, written the same way on every system.
  std::map<std::string, fs::path> files;
  auto add = [&](const fs::path& path) {
    if (path.extension() != ".meta") {
      const std::u8string name =
          path.lexically_relative(assets).generic_u8string();
      files.emplace(std::string(name.begin(), name.end()), path);
    }
  };
  for (const std::string& entry : paths) {
    const fs::path path =
        (assets / std::u8string(entry.begin(), entry.end())).lexically_normal();
    std::error_code error;
    if (fs::is_directory(path, error)) {
      for (const auto& file : fs::recursive_directory_iterator(path, error)) {
        if (file.is_regular_file()) {
          add(file.path());
        }
      }
    } else if (fs::is_regular_file(path, error)) {
      add(path);
    } else {
      LOG_WARN("Compatibility: there is no '{}' in the assets", entry);
    }
  }
  if (files.empty()) {
    return "";
  }
  std::string all;
  for (const auto& [name, path] : files) {
    const std::string content = ReadWithoutReturns(path);
    // With the sizes, so that nothing moves between a name and its content.
    all += std::format("{} {}\n{}{}", name.size(), content.size(), name,
                       content);
  }
  return Sha256Hex(all).substr(0, 12);
}

}  // namespace wiesel
