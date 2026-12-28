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

Skybox::Skybox(std::shared_ptr<Texture> texture) : texture_(texture) {
  descriptors_ = Engine::renderer()->CreateSkyboxDescriptors(texture_);
}

Skybox::~Skybox() {}

}  // namespace wiesel