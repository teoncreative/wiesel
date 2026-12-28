//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "asset/w_image_file.h"

#include "asset/w_asset_manager.h"
#include "asset/w_texture_loader.h"
#include "util/w_vfs.h"
#include "w_engine.h"

namespace wiesel {

static DecodedTextureData ReadBakedPixels(const std::string& vfs_path) {
  const AssetHandle handle = Engine::asset_manager().FindBySourcePath(vfs_path);
  std::optional<TextureImage> image = LoadTextureImage(handle);
  if (!image) {
    return {};
  }
  const TextureImage plain = Decompress(*image);
  const TextureImage::Level& level = plain.levels[0];
  DecodedTextureData out;
  // Freed by stb like every other picture.
  out.pixels = static_cast<stbi_uc*>(std::malloc(level.size));
  if (out.pixels) {
    std::memcpy(out.pixels, plain.data.data() + level.offset, level.size);
    out.width = static_cast<int>(level.width);
    out.height = static_cast<int>(level.height);
    out.channels = STBI_rgb_alpha;
    out.has_semi_transparency = plain.has_semi_transparency;
  }
  return out;
}

DecodedTextureData ReadImageFile(const std::string& vfs_path) {
  if (!Engine::vfs()->FileExists(vfs_path)) {
    return ReadBakedPixels(vfs_path);
  }
  VfsFile file = Engine::vfs()->Open(vfs_path);
  DecodedTextureData out;
  out.pixels = stbi_load_from_memory(file.Data(), static_cast<int>(file.Size()),
                                     &out.width, &out.height, &out.channels,
                                     STBI_rgb_alpha);
  if (out.pixels) {
    out.has_semi_transparency = HasSemiTransparency(
        out.pixels, static_cast<size_t>(out.width) * out.height);
  }
  return out;
}

}  // namespace wiesel
