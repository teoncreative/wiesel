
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
#include <string>

namespace wiesel {

// The commit the files of a folder are from, such as "86463ae", with a + when
// they are not all as they were committed. Empty without git, or where the
// folder is in no repository.
std::string FindGitCommit(const std::filesystem::path& folder);

// Creates a folder for files that can be made again, which git leaves out
// without anybody having to know of it. False when there is no writing to it.
bool CreateGeneratedFolder(const std::filesystem::path& folder);

}  // namespace wiesel
