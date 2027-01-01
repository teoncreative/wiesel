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

#include "rendering/w_skybox.h"

#include <span>

#include "asset/w_asset_manager.h"
#include "asset/w_bake_cache.h"
#include "util/w_logger.h"
#include "w_engine.h"

namespace wiesel {

std::vector<std::string> FindSkyboxFiles(const SkyboxAssetData& skybox) {
  std::span<const AssetHandle> textures =
      skybox.type == SkyboxType::Cubemap
          ? std::span<const AssetHandle>(skybox.face_handles)
          : std::span<const AssetHandle>(&skybox.source_handle, 1);
  std::vector<std::string> files;
  for (const AssetHandle& texture : textures) {
    const AssetMetadata* meta = Engine::asset_manager().GetMetadata(texture);
    if (!meta || meta->type != AssetType::Texture) {
      LOG_ERROR("Skybox without a picture, no texture has the handle '{}'",
                texture.ToString());
      return {};
    }
    files.push_back(meta->virtual_source_path);
  }
  return files;
}

namespace {

constexpr BakeKey kSkyLightKey = {.version = kSkyLightBakeVersion};

std::vector<std::string> FindSkyFiles(const AssetHandle& handle) {
  const auto data =
      Engine::asset_manager().LoadAndGet<SkyboxAssetData>(handle);
  return data ? FindSkyboxFiles(*data) : std::vector<std::string>();
}

SkyLight BuildAndStore(const AssetHandle& handle, const SkyPicture& picture,
                       std::vector<std::string> files) {
  SkyLight light = BuildSkyLight(picture);
  // The asset says which files they are.
  files.push_back(
      Engine::asset_manager().GetMetadata(handle)->virtual_source_path);
  BakeCache::Store(handle, kSkyLightKey, files, light.Serialize());
  return light;
}

std::span<const uint8_t> AsBytes(const std::vector<SkyLight::Pixel>& pixels) {
  return {reinterpret_cast<const uint8_t*>(pixels.data()),
          pixels.size() * sizeof(SkyLight::Pixel)};
}

}  // namespace

bool IsSkyLightBaked(const AssetHandle& handle) {
  return BakeCache::FreshSources(handle, kSkyLightKey).has_value();
}

bool BakeSkyLight(const AssetHandle& handle) {
  std::vector<std::string> files = FindSkyFiles(handle);
  const SkyPicture picture = ReadSkyPicture(files);
  if (!picture) {
    return false;
  }
  BuildAndStore(handle, picture, std::move(files));
  return true;
}

Skybox::Skybox(const SkyPicture& picture, const SkyLight& light) {
  std::shared_ptr<Renderer> renderer = Engine::renderer();
  texture_ = renderer->CreateCubemapTexture(
      picture.pixels, VK_FORMAT_R8G8B8A8_UNORM, picture.size, 1);
  diffuse_light_ = renderer->CreateCubemapTexture(
      AsBytes(light.diffuse), VK_FORMAT_R16G16B16A16_SFLOAT,
      SkyLight::kDiffuseSize, 1);
  mirrored_light_ = renderer->CreateCubemapTexture(
      AsBytes(light.mirrored), VK_FORMAT_R16G16B16A16_SFLOAT,
      SkyLight::kMirroredSize, SkyLight::kMirroredLevels);
  descriptors_ = renderer->CreateSkyboxDescriptors(texture_);
}

std::shared_ptr<Skybox> LoadSkybox(const AssetHandle& handle) {
  std::vector<std::string> files = FindSkyFiles(handle);
  const SkyPicture picture = ReadSkyPicture(files);
  if (!picture) {
    return nullptr;
  }
  const std::optional<std::vector<uint8_t>> baked =
      BakeCache::Load(handle, kSkyLightKey);
  std::optional<SkyLight> light =
      baked ? SkyLight::Parse(*baked) : std::nullopt;
  if (!light) {
    light = BuildAndStore(handle, picture, std::move(files));
  }
  return std::make_shared<Skybox>(picture, *light);
}

std::shared_ptr<Skybox> LoadDefaultSkybox() {
  const SkyPicture picture = ReadSkyPicture({kDefaultSkyboxFile});
  return picture ? std::make_shared<Skybox>(picture, BuildSkyLight(picture))
                 : nullptr;
}

}  // namespace wiesel