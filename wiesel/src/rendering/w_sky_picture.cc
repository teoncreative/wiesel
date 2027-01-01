//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "rendering/w_sky_picture.h"

#include "asset/w_image_file.h"
#include "util/w_logger.h"

namespace wiesel {

namespace {

constexpr uint32_t kPixelBytes = 4;

SkyPicture MakeEmpty(uint32_t size) {
  return {size, std::vector<uint8_t>(size_t{6} * size * size * kPixelBytes)};
}

// Takes a side out of a larger picture, from column `x` and row `y` on.
void CopySide(SkyPicture& sky, uint32_t side, const DecodedTextureData& from,
              uint32_t x, uint32_t y) {
  const size_t row_bytes = size_t{sky.size} * kPixelBytes;
  for (uint32_t row = 0; row < sky.size; row++) {
    std::memcpy(
        sky.pixels.data() + (size_t{side} * sky.size + row) * row_bytes,
        from.pixels + (size_t{y + row} * from.width + x) * kPixelBytes,
        row_bytes);
  }
}

SkyPicture ReadSides(const std::vector<std::string>& files) {
  SkyPicture sky;
  for (uint32_t side = 0; side < 6; side++) {
    const DecodedTextureData picture = ReadImageFile(files[side]);
    if (!picture) {
      LOG_ERROR("Could not read a side of a sky, {}", files[side]);
      return {};
    }
    if (side == 0) {
      sky = MakeEmpty(static_cast<uint32_t>(picture.width));
    }
    if (picture.width != static_cast<int>(sky.size) ||
        picture.height != picture.width) {
      LOG_ERROR("The sides of a sky are squares of one size: {} has {} x {}",
                files[side], picture.width, picture.height);
      return {};
    }
    CopySide(sky, side, picture, 0, 0);
  }
  return sky;
}

SkyPicture FromPanorama(const DecodedTextureData& panorama) {
  const int width = panorama.width;
  const int height = panorama.height;
  auto pixel = [&](int x, int y) {
    x = ((x % width) + width) % width;
    y = std::clamp(y, 0, height - 1);
    return panorama.pixels + (size_t{1} * y * width + x) * kPixelBytes;
  };
  SkyPicture sky = MakeEmpty(static_cast<uint32_t>(height));
  uint8_t* out = sky.pixels.data();
  const auto size = static_cast<float>(sky.size);
  for (uint32_t side = 0; side < 6; side++) {
    for (uint32_t row = 0; row < sky.size; row++) {
      for (uint32_t column = 0; column < sky.size; column++) {
        const glm::vec3 direction = glm::normalize(SkyDirection(
            side, 2.0f * (static_cast<float>(column) + 0.5f) / size - 1.0f,
            2.0f * (static_cast<float>(row) + 0.5f) / size - 1.0f));
        const float u =
            std::atan2(direction.z, direction.x) / glm::two_pi<float>() + 0.5f;
        const float v = 0.5f - std::asin(std::clamp(direction.y, -1.0f, 1.0f)) /
                                   glm::pi<float>();
        const float x = u * static_cast<float>(width) - 0.5f;
        const float y = v * static_cast<float>(height) - 0.5f;
        const int left = static_cast<int>(std::floor(x));
        const int top = static_cast<int>(std::floor(y));
        const float across = x - static_cast<float>(left);
        const float down = y - static_cast<float>(top);
        const uint8_t* corners[] = {pixel(left, top), pixel(left + 1, top),
                                    pixel(left, top + 1),
                                    pixel(left + 1, top + 1)};
        for (uint32_t channel = 0; channel < kPixelBytes; channel++) {
          const float above = glm::mix<float>(corners[0][channel],
                                              corners[1][channel], across);
          const float below = glm::mix<float>(corners[2][channel],
                                              corners[3][channel], across);
          *out++ = static_cast<uint8_t>(
              std::clamp(glm::mix(above, below, down), 0.0f, 255.0f));
        }
      }
    }
  }
  return sky;
}

}  // namespace

glm::vec3 SkyDirection(uint32_t side, float s, float t) {
  switch (side) {
    case 0:
      return {1.0f, -t, -s};
    case 1:
      return {-1.0f, -t, s};
    case 2:
      return {s, 1.0f, t};
    case 3:
      return {s, -1.0f, -t};
    case 4:
      return {s, -t, 1.0f};
    default:
      return {-s, -t, -1.0f};
  }
}

SkyPicture ReadSkyPicture(const std::vector<std::string>& files) {
  if (files.size() == 6) {
    return ReadSides(files);
  }
  if (files.size() != 1) {
    return {};
  }
  const DecodedTextureData picture = ReadImageFile(files[0]);
  if (!picture) {
    LOG_ERROR("Could not read the sky {}", files[0]);
    return {};
  }
  const auto width = static_cast<uint32_t>(picture.width);
  const auto height = static_cast<uint32_t>(picture.height);
  if (width == height * 6) {
    SkyPicture sky = MakeEmpty(height);
    for (uint32_t side = 0; side < 6; side++) {
      CopySide(sky, side, picture, side * height, 0);
    }
    return sky;
  }
  if (width == height * 2) {
    return FromPanorama(picture);
  }
  if (width % 4 == 0 && height % 3 == 0 && width / 4 == height / 3) {
    //       +Y
    // -X    +Z    +X    -Z
    //       -Y
    constexpr uint32_t kPlaces[6][2] = {{2, 1}, {0, 1}, {1, 0},
                                        {1, 2}, {1, 1}, {3, 1}};
    SkyPicture sky = MakeEmpty(width / 4);
    for (uint32_t side = 0; side < 6; side++) {
      CopySide(sky, side, picture, kPlaces[side][0] * sky.size,
               kPlaces[side][1] * sky.size);
    }
    return sky;
  }
  LOG_ERROR("A sky of {} x {} is no panorama, strip or cross: {}", width,
            height, files[0]);
  return {};
}

}  // namespace wiesel
