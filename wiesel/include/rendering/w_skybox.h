//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

//
// Created by Metehan Gezer on 18/04/2025.
//

#ifndef WIESEL_SKYBOX_HPP
#define WIESEL_SKYBOX_HPP

#include <array>
#include "asset/w_asset_handle.h"
#include "rendering/w_sky_light.h"
#include "rendering/w_texture.h"
#include "util/w_utils.h"
#include "w_pch.h"

namespace wiesel {

enum class SkyboxType { Panorama, Cubemap, Cross };

struct SkyboxAssetData {
  SkyboxType type = SkyboxType::Panorama;
  AssetHandle source_handle;  // for panorama/cross types
  std::array<AssetHandle, 6>
      face_handles;  // for cubemap: right, left, top, bottom, front, back
};

// The sky of a scene that has none of its own.
inline constexpr const char* kDefaultSkyboxFile =
    "engine://textures/default_skybox.png";

// The image files of a skybox: the six faces of a cubemap in the order above,
// otherwise the one source. Empty, with an error, when a texture is missing.
std::vector<std::string> FindSkyboxFiles(const SkyboxAssetData& skybox);

// Whether the light of a sky asset is baked and nothing it was made from
// changed since.
bool IsSkyLightBaked(const AssetHandle& handle);

// Bakes the light of a sky asset. False when its pictures cannot be read.
bool BakeSkyLight(const AssetHandle& handle);

// A sky on the GPU, with the light it gives, see SkyLight.
class Skybox {
 public:
  Skybox(const SkyPicture& picture, const SkyLight& light);

  std::shared_ptr<Texture> texture_;
  std::shared_ptr<Texture> diffuse_light_;
  std::shared_ptr<Texture> mirrored_light_;
  std::shared_ptr<DescriptorSet> descriptors_;
};

// Null, with an error, when something of it is missing.
std::shared_ptr<Skybox> LoadSkybox(const AssetHandle& handle);
std::shared_ptr<Skybox> LoadDefaultSkybox();

}  // namespace wiesel

#endif  //WIESEL_SKYBOX_HPP
