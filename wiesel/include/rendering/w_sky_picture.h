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

#include <cstdint>
#include <string>
#include <vector>

#include "w_pch.h"

namespace wiesel {

// The six sides of a sky, in the order +X, -X, +Y, -Y, +Z, -Z.
struct SkyPicture {
  uint32_t size = 0;            // of a side, in pixels
  std::vector<uint8_t> pixels;  // 4 bytes each, one side after another

  explicit operator bool() const { return size > 0; }
};

// Where a point of a side lies, seen from the middle. `s` goes to the right
// and `t` down, both from -1 to 1. Not normalized.
glm::vec3 SkyDirection(uint32_t side, float s, float t);

// Reads a sky from one file per side, or from a single one: a panorama twice
// as wide as high, a strip of six sides or a cross of 4 x 3. Empty, with an
// error, when that does not work.
SkyPicture ReadSkyPicture(const std::vector<std::string>& files);

}  // namespace wiesel
