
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

#include <memory>
#include <string>
#include <vector>

#include "asset/w_asset_handle.h"
#include "asset/w_bake_cache.h"
#include "asset/w_image_file.h"

struct aiScene;

namespace wiesel {

struct AssetMetadata;
struct Model;

// Load a model asset (Assimp import, mesh GPU upload, child texture loading).
bool LoadModelAsset(AssetHandle handle);

// A model with the vertices and indices of its meshes, for colliders and the
// like. A loaded one gives them up when the GPU has them, so this may read the
// file again. Null when there is no such model.
std::shared_ptr<const Model> LoadModelGeometry(const AssetHandle& handle);

// What the baked form of a model depends on besides its files. Nothing for one
// that is not to be baked.
std::optional<BakeKey> ModelBakeKey(const AssetMetadata& meta);

// Whether the bake cache has all of a model, and everything it uses is linked,
// so loading it does not touch the model file.
bool IsModelBaked(const AssetHandle& handle);

// Whether every texture, material and clip in the file of a model has its
// handle in the .meta. Loading the model from a folder adds the missing ones.
bool AreModelLinksComplete(AssetHandle handle);

// The pixels of a texture inside a model file, "app://hero.glb#texture_0".
DecodedTextureData DecodeEmbeddedTexture(const std::string& path);

// Import an Assimp scene from a VFS path. `files` gets every file that was
// read for it.
std::unique_ptr<aiScene> LoadAssimpScene(
    const std::string& path, bool convert_to_left_handed = true,
    std::vector<std::string>* files = nullptr);

}  // namespace wiesel
