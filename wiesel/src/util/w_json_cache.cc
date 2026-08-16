//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "util/w_json_cache.h"

#include <chrono>
#include <filesystem>
#include <iterator>
#include <mutex>
#include <optional>
#include <unordered_map>

#include "util/w_logger.h"
#include "util/w_vfs.h"
#include "w_engine.h"

namespace wiesel::json_cache {

namespace {

struct Entry {
  std::shared_ptr<const nlohmann::json> document;
  int64_t modified_time = 0;
};

// Assets load on the thread pool, so this is reachable from more than the main
// thread. The lock is held across the parse rather than only around the map:
// two threads asking for the same uncached file would otherwise both parse it,
// which is the cost this exists to avoid.
std::mutex g_mutex;
std::unordered_map<std::string, Entry> g_entries;

// The file's modified time in whatever resolution the filesystem keeps, or 0
// when nothing physical backs the path. Deliberately not rounded to seconds:
// two saves inside the same second is exactly what editing a file looks like,
// and a one second resolution would serve the first version of both.
int64_t ModifiedTime(const std::string& virtual_path) {
  std::optional<std::filesystem::path> physical =
      Engine::vfs()->GetPhysicalPath(virtual_path);
  if (!physical) {
    return 0;
  }
  std::error_code ec;
  std::filesystem::file_time_type time =
      std::filesystem::last_write_time(*physical, ec);
  if (ec) {
    return 0;
  }
  return static_cast<int64_t>(time.time_since_epoch().count());
}

}  // namespace

std::shared_ptr<const nlohmann::json> Get(const std::string& virtual_path) {
  std::lock_guard<std::mutex> lock(g_mutex);

  int64_t modified = ModifiedTime(virtual_path);
  auto it = g_entries.find(virtual_path);
  if (it != g_entries.end() && it->second.modified_time == modified) {
    return it->second.document;
  }

  VfsFile file = Engine::vfs()->Open(virtual_path);
  if (!file) {
    LOG_ERROR("Failed to open JSON file: {}", virtual_path);
    return nullptr;
  }

  std::string content((std::istreambuf_iterator<char>(file.Stream())),
                      std::istreambuf_iterator<char>());

  auto document = std::make_shared<nlohmann::json>();
  try {
    *document = nlohmann::json::parse(content);
  } catch (const nlohmann::json::parse_error& e) {
    // Deliberately not cached. A file that fails to parse is usually one being
    // edited, and caching the failure would make the fix invisible until the
    // next run.
    LOG_ERROR("Failed to parse {}: {}", virtual_path, e.what());
    return nullptr;
  }

  // Only on a miss, so a file showing up here repeatedly means something is
  // rewriting it, not that the cache is doing nothing.
  LOG_DEBUG("Parsed {}", virtual_path);

  g_entries[virtual_path] = Entry{document, modified};
  return document;
}

void Invalidate(const std::string& virtual_path) {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_entries.erase(virtual_path);
}

void Clear() {
  std::lock_guard<std::mutex> lock(g_mutex);
  g_entries.clear();
}

size_t Size() {
  std::lock_guard<std::mutex> lock(g_mutex);
  return g_entries.size();
}

}  // namespace wiesel::json_cache
