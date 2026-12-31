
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

#include <string_view>

namespace wiesel {

// What this program was built from. The values are put in by the build, see
// cmake/build_info.cmake. Without git there is no commit and no branch.
struct BuildInfo {
  std::string_view commit;  // as FindGitCommit has it
  std::string_view branch;
  std::string_view time;  // UTC, when there was last something to build
  // SHA-256 of Internals.cs, which has to fit to the program.
  std::string_view script_api;
};

extern const BuildInfo kBuildInfo;

}  // namespace wiesel
