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

#include "w_pch.h"

namespace wiesel {

// A picture in main memory, with its mip levels, as the GPU gets it.
struct TextureImage {
  // The values are saved.
  enum class Format : uint32_t {
    kRgba8 = 0,
    kBc7 = 1,  // 4 x 4 pixels in 16 bytes, a quarter of kRgba8
  };

  struct Level {
    uint32_t width = 0;
    uint32_t height = 0;
    uint64_t offset = 0;  // into `data`
    uint64_t size = 0;
  };

  Format format = Format::kRgba8;
  // Some pixels are neither opaque nor invisible, so it has to be blended.
  bool has_semi_transparency = false;
  std::vector<Level> levels;  // the largest first
  std::vector<uint8_t> data;

  uint32_t Width() const { return levels.empty() ? 0 : levels[0].width; }

  uint32_t Height() const { return levels.empty() ? 0 : levels[0].height; }

  // The level to start with when the `skip` largest ones are left out. Stops
  // before a texture gets too small to show anything.
  uint32_t FirstLevel(int skip) const;

  VkFormat VulkanFormat(bool srgb) const;

  std::vector<uint8_t> Serialize() const;
  static std::optional<TextureImage> Parse(const std::vector<uint8_t>& data);
};

struct TextureImageOptions {
  bool mipmaps = true;
  bool compress = true;
  // The colors are sRGB, so they are averaged as light.
  bool srgb = true;
  // Alpha says how much of a pixel is there. Otherwise it is one more value
  // that has nothing to do with the others.
  bool alpha_is_coverage = true;
};

// Whether pixels of 4 bytes hold any that are neither opaque nor invisible.
bool HasSemiTransparency(const uint8_t* rgba, size_t pixel_count);

TextureImage BuildTextureImage(const uint8_t* rgba, uint32_t width,
                               uint32_t height,
                               const TextureImageOptions& options);

// The same picture without compression.
TextureImage Decompress(const TextureImage& image);

}  // namespace wiesel
