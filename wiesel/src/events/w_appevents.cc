//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "events/w_appevents.h"

#include "util/w_logger.h"

namespace wiesel {

std::string FileDroppedEvent::GetName() const {
  const std::u8string name = path_.filename().u8string();
  return {name.begin(), name.end()};
}

const std::string* FileDroppedEvent::Read() {
  if (!tried_) {
    tried_ = true;
    std::error_code error;
    if (!std::filesystem::is_regular_file(path_, error)) {
      LOG_INFO("Dropped and left out, not a file: {}", GetName());
    } else if (std::filesystem::file_size(path_, error) > kMaxBytes) {
      LOG_INFO("Dropped and left out, over {} MB: {}",
               kMaxBytes / (1024 * 1024), GetName());
    } else if (std::ifstream file(path_, std::ios::binary); file) {
      content_.emplace((std::istreambuf_iterator<char>(file)),
                       std::istreambuf_iterator<char>());
    } else {
      LOG_WARN("Dropped and left out, cannot be read: {}", GetName());
    }
  }
  return content_ ? &*content_ : nullptr;
}

}  // namespace wiesel
