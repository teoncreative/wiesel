//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "game/w_asset_reduction.h"

#include <stb_image_resize2.h>
#include <stb_image_write.h>

#include "asset/w_image_file.h"
#include "rendering/w_mesh.h"
#include "rendering/w_mesh_lod.h"
#include "rendering/w_texture_image.h"
#include "util/w_logger.h"

namespace wiesel {

namespace {

// Of the six sides, for the layouts ReadSkyPicture knows. A file per side is
// one itself.
uint32_t SkySide(uint32_t width, uint32_t height) {
  if (width == height * 2 || width == height) {
    return height;
  }
  return width == height * 6 ? height : width / 4;
}

void Append(void* context, void* data, int size) {
  auto* out = static_cast<std::vector<uint8_t>*>(context);
  const auto* bytes = static_cast<const uint8_t*>(data);
  out->insert(out->end(), bytes, bytes + size);
}

// The coarsest level that is close enough to the full mesh, 0 for itself.
size_t FindFirstLevel(const Mesh& mesh, float error) {
  const float largest_error = error * glm::length(mesh.bounds.Extents()) * 2.0f;
  size_t level = 0;
  while (level < mesh.lods.size() &&
         mesh.lods[level].error <= largest_error) {
    level++;
  }
  return level;
}

}  // namespace

bool ReduceTexture(TextureImage& image, uint32_t max_size) {
  if (max_size == 0) {
    return false;
  }
  size_t first = 0;
  while (first + 1 < image.levels.size() &&
         std::max(image.levels[first].width, image.levels[first].height) >
             max_size) {
    first++;
  }
  if (first == 0) {
    return false;
  }
  const glm::uvec2 size = image.PictureSize();
  image.left_out = {.levels = image.left_out.levels +
                              static_cast<uint32_t>(first),
                    .width = size.x,
                    .height = size.y};
  std::vector<uint8_t> data;
  std::vector<TextureImage::Level> levels(image.levels.begin() + first,
                                          image.levels.end());
  for (TextureImage::Level& level : levels) {
    const auto begin = image.data.begin() + static_cast<ptrdiff_t>(level.offset);
    level.offset = data.size();
    data.insert(data.end(), begin, begin + static_cast<ptrdiff_t>(level.size));
  }
  image.levels = std::move(levels);
  image.data = std::move(data);
  return true;
}

bool ReduceModel(Model& model, float error) {
  bool reduced = false;
  for (const std::shared_ptr<Mesh>& mesh : model.meshes) {
    const size_t level = FindFirstLevel(*mesh, error);
    if (level == 0) {
      continue;
    }
    const auto full = static_cast<uint32_t>(mesh->indices.size());
    auto indices_of = [&](const MeshLod& lod) {
      const auto begin = mesh->lod_indices.begin() + (lod.first_index - full);
      return std::vector<Index>(begin, begin + lod.index_count);
    };
    std::vector<Index> indices = indices_of(mesh->lods[level - 1]);
    std::vector<Index> lod_indices;
    std::vector<MeshLod> lods;
    for (size_t i = level; i < mesh->lods.size(); i++) {
      MeshLod lod = mesh->lods[i];
      const std::vector<Index> own = indices_of(lod);
      lod.first_index =
          static_cast<uint32_t>(indices.size() + lod_indices.size());
      lod_indices.insert(lod_indices.end(), own.begin(), own.end());
      lods.push_back(lod);
    }
    mesh->indices = std::move(indices);
    mesh->lod_indices = std::move(lod_indices);
    mesh->lods = std::move(lods);
    OptimizeMesh(*mesh);
    reduced = true;
  }
  return reduced;
}

std::optional<std::vector<uint8_t>> ReduceSkyPicture(
    const std::string& vfs_path, uint32_t max_size) {
  const DecodedTextureData picture = ReadImageFile(vfs_path);
  if (!picture || max_size == 0) {
    return std::nullopt;
  }
  const auto width = static_cast<uint32_t>(picture.width);
  const auto height = static_cast<uint32_t>(picture.height);
  // Halved, so that the sides stay whole pixels.
  uint32_t divisor = 1;
  while (SkySide(width, height) / divisor > max_size &&
         width % (divisor * 2) == 0 && height % (divisor * 2) == 0) {
    divisor *= 2;
  }
  if (divisor == 1) {
    return std::nullopt;
  }
  const int new_width = static_cast<int>(width / divisor);
  const int new_height = static_cast<int>(height / divisor);
  std::vector<uint8_t> pixels(size_t{4} * new_width * new_height);
  stbir_resize_uint8_srgb(picture.pixels, picture.width, picture.height, 0,
                          pixels.data(), new_width, new_height, 0, STBIR_RGBA);
  for (size_t i = 0; i < pixels.size() / 4; i++) {
    std::copy_n(&pixels[i * 4], 3, &pixels[i * 3]);
  }
  std::vector<uint8_t> file;
  const std::string extension =
      std::filesystem::path(vfs_path).extension().string();
  // Readers go by the content, not by the name.
  const bool is_jpeg = extension == ".jpg" || extension == ".jpeg";
  constexpr int kJpegQuality = 95;
  const int written =
      is_jpeg ? stbi_write_jpg_to_func(Append, &file, new_width, new_height, 3,
                                       pixels.data(), kJpegQuality)
              : stbi_write_png_to_func(Append, &file, new_width, new_height, 3,
                                       pixels.data(), new_width * 3);
  if (written == 0) {
    LOG_ERROR("Could not make a smaller {}", vfs_path);
    return std::nullopt;
  }
  return file;
}

}  // namespace wiesel
