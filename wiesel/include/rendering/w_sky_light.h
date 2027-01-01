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
#include <optional>
#include <vector>

#include "rendering/w_sky_picture.h"

namespace wiesel {

// Raise it when the same sky gives another light.
inline constexpr uint32_t kSkyLightBakeVersion = 1;

// How a sky lights a scene, as two cube textures. A pixel is four half floats,
// in the colors of the picture.
struct SkyLight {
  static constexpr uint32_t kDiffuseSize = 32;
  static constexpr uint32_t kMirroredSize = 128;
  static constexpr uint32_t kMirroredLevels = 5;
  using Pixel = uint64_t;

  // What arrives at a matte surface that faces a direction.
  std::vector<Pixel> diffuse;
  // What a surface mirrors from a direction: the first level for a smooth one,
  // the last for one as rough as can be. The six sides of a level follow each
  // other.
  std::vector<Pixel> mirrored;

  std::vector<uint8_t> Serialize() const;
  static std::optional<SkyLight> Parse(const std::vector<uint8_t>& data);
};

// Takes a tenth of a second, so it is baked with the sky. On the processor,
// since doing it at once is what the GPU of a phone gives up on.
SkyLight BuildSkyLight(const SkyPicture& picture);

}  // namespace wiesel
