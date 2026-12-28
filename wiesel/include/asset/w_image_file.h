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

#include <stb_image.h>

#include <string>
#include <utility>

#include "w_pch.h"

namespace wiesel {

// The pixels of a picture, 4 bytes each.
struct DecodedTextureData {
  stbi_uc* pixels = nullptr;
  int width = 0;
  int height = 0;
  int channels = 0;  // of the file

  bool has_semi_transparency = false;

  ~DecodedTextureData() {
    if (pixels) {
      stbi_image_free(pixels);
    }
  }

  DecodedTextureData() = default;

  explicit operator bool() const { return pixels != nullptr; }

  DecodedTextureData(DecodedTextureData&& o) noexcept
      : pixels(o.pixels),
        width(o.width),
        height(o.height),
        channels(o.channels),
        has_semi_transparency(o.has_semi_transparency) {
    o.pixels = nullptr;
  }

  DecodedTextureData& operator=(DecodedTextureData&& o) noexcept {
    if (pixels) {
      stbi_image_free(pixels);
    }
    pixels = o.pixels;
    width = o.width;
    height = o.height;
    channels = o.channels;
    has_semi_transparency = o.has_semi_transparency;
    o.pixels = nullptr;
    return *this;
  }

  DecodedTextureData(const DecodedTextureData&) = delete;
  DecodedTextureData& operator=(const DecodedTextureData&) = delete;
};

// Reads a picture file. An exported game may only have what was baked from
// the file, and gets its pixels back from that. Empty when neither works.
DecodedTextureData ReadImageFile(const std::string& vfs_path);

}  // namespace wiesel
