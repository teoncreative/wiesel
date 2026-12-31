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

#include <filesystem>
#include <span>
#include <string>

namespace wiesel {

// 12 hex digits for the files that decide whether two versions of a game fit
// together. `paths` are files and folders below `assets`. The same files give
// the same digits on every system: line endings do not count, and neither do
// .meta files. Empty without paths.
std::string HashCompatibility(const std::filesystem::path& assets,
                              std::span<const std::string> paths);

}  // namespace wiesel
