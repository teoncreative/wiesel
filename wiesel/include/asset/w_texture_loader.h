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

#include <optional>

#include "asset/w_asset_handle.h"
#include "asset/w_bake_cache.h"
#include "rendering/w_texture_image.h"

namespace wiesel {

struct AssetMetadata;
struct TextureAssetProperties;

// Loads a texture asset, a file of its own or one inside a model.
bool LoadTextureAsset(AssetHandle handle);

// The picture of a texture asset as it goes to the GPU. Comes out of the bake
// cache, or with `may_bake` is baked and stored there. Nothing for an asset
// that is not to be baked, without a cache, or when the file cannot be read.
std::optional<TextureImage> LoadTextureImage(const AssetHandle& handle,
                                             bool may_bake = true);

// What the baked form of a texture asset depends on besides its file. Nothing
// for one that is not to be baked.
std::optional<BakeKey> TextureBakeKey(const AssetMetadata& meta);

// What baking makes of a picture with these properties.
TextureImageOptions BakeOptions(const TextureAssetProperties& properties,
                                uint32_t width, uint32_t height);

}  // namespace wiesel
