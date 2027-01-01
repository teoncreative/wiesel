//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "rendering/w_texture_image.h"

#include <bc7decomp.h>
#include <bc7enc.h>
#include <stb_image_resize2.h>

#include "asset/w_bake_cache.h"

namespace wiesel {

namespace {

constexpr uint32_t kBlockSize = 4;
constexpr uint32_t kPixelBytes = 4;

uint32_t BlockCount(uint32_t pixels) {
  return (pixels + kBlockSize - 1) / kBlockSize;
}

const bc7enc_compress_block_params& CompressionParams() {
  static const bc7enc_compress_block_params params = []() {
    bc7enc_compress_block_init();
    bc7enc_compress_block_params result;
    bc7enc_compress_block_params_init(&result);
    // Every channel counts the same. Many textures keep numbers in their
    // colors, and nothing in the file says which.
    bc7enc_compress_block_params_init_linear_weights(&result);
    return result;
  }();
  return params;
}

std::vector<uint8_t> CompressLevel(const uint8_t* rgba, uint32_t width,
                                   uint32_t height) {
  const bc7enc_compress_block_params& params = CompressionParams();
  const uint32_t columns = BlockCount(width);
  const uint32_t rows = BlockCount(height);
  std::vector<uint8_t> out(static_cast<size_t>(columns) * rows *
                           BC7ENC_BLOCK_SIZE);
  uint8_t* target = out.data();
  uint8_t block[kBlockSize * kBlockSize * kPixelBytes];
  for (uint32_t by = 0; by < rows; by++) {
    for (uint32_t bx = 0; bx < columns; bx++) {
      for (uint32_t y = 0; y < kBlockSize; y++) {
        // Blocks that stick out repeat the last row and column.
        const uint32_t from_y = std::min(by * kBlockSize + y, height - 1);
        for (uint32_t x = 0; x < kBlockSize; x++) {
          const uint32_t from_x = std::min(bx * kBlockSize + x, width - 1);
          std::memcpy(block + (y * kBlockSize + x) * kPixelBytes,
                      rgba + (static_cast<size_t>(from_y) * width + from_x) *
                                 kPixelBytes,
                      kPixelBytes);
        }
      }
      bc7enc_compress_block(target, block, &params);
      target += BC7ENC_BLOCK_SIZE;
    }
  }
  return out;
}

std::vector<uint8_t> DecompressLevel(const uint8_t* blocks, uint32_t width,
                                     uint32_t height) {
  std::vector<uint8_t> out(static_cast<size_t>(width) * height * kPixelBytes);
  bc7decomp::color_rgba block[kBlockSize * kBlockSize];
  for (uint32_t by = 0; by < BlockCount(height); by++) {
    for (uint32_t bx = 0; bx < BlockCount(width); bx++) {
      bc7decomp::unpack_bc7(blocks, block);
      blocks += BC7ENC_BLOCK_SIZE;
      const uint32_t x0 = bx * kBlockSize;
      const uint32_t columns = std::min(kBlockSize, width - x0);
      for (uint32_t y = 0; y < kBlockSize && by * kBlockSize + y < height;
           y++) {
        const size_t row = static_cast<size_t>(by * kBlockSize + y) * width;
        std::memcpy(out.data() + (row + x0) * kPixelBytes,
                    block + y * kBlockSize, columns * kPixelBytes);
      }
    }
  }
  return out;
}

void AddLevel(TextureImage& image, uint32_t width, uint32_t height,
              const std::vector<uint8_t>& bytes) {
  image.levels.push_back({width, height, image.data.size(), bytes.size()});
  image.data.insert(image.data.end(), bytes.begin(), bytes.end());
}

std::vector<uint8_t> Halve(const std::vector<uint8_t>& rgba, uint32_t width,
                           uint32_t height, uint32_t new_width,
                           uint32_t new_height,
                           const TextureImageOptions& options) {
  std::vector<uint8_t> out(static_cast<size_t>(new_width) * new_height *
                           kPixelBytes);
  const stbir_pixel_layout layout =
      options.alpha_is_coverage ? STBIR_RGBA : STBIR_4CHANNEL;
  // The plain average, like the GPU makes it. Sharper filters ring around
  // hard edges and shift data that is kept in colors.
  stbir_resize(rgba.data(), static_cast<int>(width), static_cast<int>(height),
               0, out.data(), static_cast<int>(new_width),
               static_cast<int>(new_height), 0, layout,
               options.srgb ? STBIR_TYPE_UINT8_SRGB : STBIR_TYPE_UINT8,
               STBIR_EDGE_CLAMP, STBIR_FILTER_BOX);
  return out;
}

}  // namespace

bool HasSemiTransparency(const uint8_t* rgba, size_t pixel_count) {
  for (size_t i = 0; i < pixel_count; i++) {
    const uint8_t alpha = rgba[i * kPixelBytes + 3];
    if (alpha > 0 && alpha < 255) {
      return true;
    }
  }
  return false;
}

uint32_t TextureImage::FirstLevel(int skip) const {
  constexpr uint32_t kSmallest = 32;
  uint32_t first = 0;
  skip -= static_cast<int>(left_out.levels);
  while (static_cast<int>(first) < skip && first + 1 < levels.size() &&
         std::max(levels[first + 1].width, levels[first + 1].height) >=
             kSmallest) {
    first++;
  }
  return first;
}

VkFormat TextureImage::VulkanFormat(bool srgb) const {
  if (format == Format::kBc7) {
    return srgb ? VK_FORMAT_BC7_SRGB_BLOCK : VK_FORMAT_BC7_UNORM_BLOCK;
  }
  return srgb ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM;
}

std::vector<uint8_t> TextureImage::Serialize() const {
  BakeWriter writer;
  writer.Write(format);
  writer.Write(static_cast<uint8_t>(has_semi_transparency));
  writer.Write(levels);
  writer.Write(data);
  if (left_out.levels > 0) {
    writer.Write(left_out);
  }
  return writer.Take();
}

std::optional<TextureImage> TextureImage::Parse(
    const std::vector<uint8_t>& bytes) {
  BakeReader reader(bytes);
  TextureImage image;
  uint8_t semi_transparency = 0;
  reader.Read(image.format);
  reader.Read(semi_transparency);
  reader.Read(image.levels);
  reader.Read(image.data);
  image.has_semi_transparency = semi_transparency != 0;
  if (!reader.Failed() && reader.Position() < bytes.size()) {
    reader.Read(image.left_out);
  }
  if (reader.Failed() || image.levels.empty() ||
      (image.format != Format::kRgba8 && image.format != Format::kBc7)) {
    return std::nullopt;
  }
  for (const Level& level : image.levels) {
    const uint64_t expected =
        image.format == Format::kBc7
            ? static_cast<uint64_t>(BlockCount(level.width)) *
                  BlockCount(level.height) * BC7ENC_BLOCK_SIZE
            : static_cast<uint64_t>(level.width) * level.height * kPixelBytes;
    if (level.width == 0 || level.height == 0 || level.size != expected ||
        level.offset > image.data.size() ||
        level.size > image.data.size() - level.offset) {
      return std::nullopt;
    }
  }
  return image;
}

TextureImage BuildTextureImage(const uint8_t* rgba, uint32_t width,
                               uint32_t height,
                               const TextureImageOptions& options) {
  PROFILE_ZONE_SCOPED();
  TextureImage image;
  image.format = options.compress ? TextureImage::Format::kBc7
                                  : TextureImage::Format::kRgba8;
  const size_t pixel_count = static_cast<size_t>(width) * height;
  image.has_semi_transparency = HasSemiTransparency(rgba, pixel_count);

  std::vector<uint8_t> pixels(rgba, rgba + pixel_count * kPixelBytes);
  while (true) {
    AddLevel(image, width, height,
             options.compress ? CompressLevel(pixels.data(), width, height)
                              : pixels);
    if (!options.mipmaps || (width == 1 && height == 1)) {
      return image;
    }
    const uint32_t new_width = std::max(width / 2, 1u);
    const uint32_t new_height = std::max(height / 2, 1u);
    pixels = Halve(pixels, width, height, new_width, new_height, options);
    width = new_width;
    height = new_height;
  }
}

TextureImage Decompress(const TextureImage& image) {
  if (image.format == TextureImage::Format::kRgba8) {
    return image;
  }
  TextureImage out;
  out.has_semi_transparency = image.has_semi_transparency;
  out.left_out = image.left_out;
  for (const TextureImage::Level& level : image.levels) {
    AddLevel(out, level.width, level.height,
             DecompressLevel(image.data.data() + level.offset, level.width,
                             level.height));
  }
  return out;
}

}  // namespace wiesel
