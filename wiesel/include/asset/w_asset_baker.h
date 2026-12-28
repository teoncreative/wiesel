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

#include <cstddef>
#include <set>
#include <string>

namespace wiesel {

struct BakeSummary {
  size_t fresh = 0;   // were done already
  size_t baked = 0;
  size_t failed = 0;  // listed in the log
};

// The picture files that make up a sky. Skies are read from their files and
// not as textures, so these are not baked and stay in an exported game:
// compression would show in a sky.
std::set<std::string> FindSkyPictures();

// Brings the bake cache up to date for every texture and model there is,
// loaded or not. Works on all threads and returns when it is done. Call it on
// the main thread: importing a model can create assets.
BakeSummary BakeAllAssets();

}  // namespace wiesel
