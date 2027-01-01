//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "asset/w_texture_loader.h"

#include "asset/w_asset_manager.h"
#include "asset/w_asset_properties.h"
#include "asset/w_asset_upload.h"
#include "asset/w_bake_cache.h"
#include "asset/w_image_file.h"
#include "asset/w_model_loader.h"
#include "rendering/w_texture.h"

namespace wiesel {

namespace {

// Raise it when the same file and properties give another picture.
constexpr uint32_t kTextureBakeVersion = 1;
// Compressing a texture smaller than this saves next to nothing, and these
// are often tables where every pixel counts.
constexpr uint64_t kSmallestCompressed = 64 * 64;

const TextureAssetProperties& PropertiesOf(const AssetMetadata& meta) {
  static const TextureAssetProperties defaults;
  const auto* properties = meta.GetProperties<TextureAssetProperties>();
  return properties ? *properties : defaults;
}

bool IsEmbedded(const std::string& path) {
  return path.find('#') != std::string::npos;
}

DecodedTextureData DecodeSource(const std::string& path) {
  return IsEmbedded(path) ? DecodeEmbeddedTexture(path) : ReadImageFile(path);
}

SamplerProps SamplerFor(const TextureAssetProperties& properties,
                        int anisotropy) {
  SamplerProps sampler;
  const bool nearest = properties.filter_mode == TextureFilterMode::Nearest;
  sampler.mag_filter = nearest ? VK_FILTER_NEAREST : VK_FILTER_LINEAR;
  sampler.min_filter = sampler.mag_filter;
  switch (properties.wrap_mode) {
    case TextureWrapMode::Clamp:
      sampler.address_mode = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
      break;
    case TextureWrapMode::Mirror:
      sampler.address_mode = VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT;
      break;
    default:
      sampler.address_mode = VK_SAMPLER_ADDRESS_MODE_REPEAT;
      break;
  }
  if (!nearest && properties.generate_mipmaps && anisotropy > 1) {
    sampler.max_anisotropy = static_cast<float>(anisotropy);
  }
  return sampler;
}

// How many of its largest levels the settings leave out.
int QualityOf(const TextureAssetProperties& properties,
              const RendererOptions& options) {
  return properties.group == TextureGroup::Character
             ? options.character_texture_quality
             : options.texture_quality;
}

// The texture without its picture, for a run that draws nothing. It still
// counts as loaded, with its size, so whatever waits on it or reads its size
// carries on.
std::shared_ptr<Texture> MakeHeadlessTexture(const std::string& path,
                                             uint32_t width, uint32_t height,
                                             bool semi_transparent) {
  auto texture = std::make_shared<Texture>(TextureTypeDiffuse, path);
  texture->width_ = width;
  texture->height_ = height;
  texture->channels_ = STBI_rgb_alpha;
  texture->has_semi_transparency_ = semi_transparent;
  return texture;
}

}  // namespace

std::optional<BakeKey> TextureBakeKey(const AssetMetadata& meta) {
  const TextureAssetProperties& properties = PropertiesOf(meta);
  if (!properties.bake) {
    return std::nullopt;
  }
  const uint8_t settings[] = {
      static_cast<uint8_t>(properties.asset_type),
      static_cast<uint8_t>(properties.IsSrgb()),
      static_cast<uint8_t>(properties.filter_mode),
      static_cast<uint8_t>(properties.generate_mipmaps),
      static_cast<uint8_t>(properties.compression),
  };
  return BakeKey{kTextureBakeVersion, HashBytes(settings, sizeof(settings))};
}

TextureImageOptions BakeOptions(const TextureAssetProperties& properties,
                                uint32_t width, uint32_t height) {
  TextureImageOptions options;
  options.mipmaps = properties.generate_mipmaps;
  options.srgb = properties.IsSrgb();
  options.alpha_is_coverage =
      properties.asset_type != TextureAssetType::NormalMap;
  switch (properties.compression) {
    case TextureCompression::Off:
      options.compress = false;
      break;
    case TextureCompression::On:
      options.compress = true;
      break;
    case TextureCompression::Auto:
      // Sprites want exact colors, and blocks show in pixel art.
      options.compress =
          properties.asset_type != TextureAssetType::Sprite &&
          properties.filter_mode != TextureFilterMode::Nearest &&
          static_cast<uint64_t>(width) * height >= kSmallestCompressed;
      break;
  }
  return options;
}

std::optional<TextureImage> LoadTextureImage(const AssetHandle& handle,
                                             bool may_bake) {
  const AssetMetadata* meta = Engine::asset_manager().GetMetadata(handle);
  if (!meta || meta->type != AssetType::Texture) {
    return std::nullopt;
  }
  const std::optional<BakeKey> key = TextureBakeKey(*meta);
  if (!key) {
    return std::nullopt;
  }
  if (std::optional<std::vector<uint8_t>> data =
          BakeCache::Load(handle, *key)) {
    if (std::optional<TextureImage> image = TextureImage::Parse(*data)) {
      return image;
    }
  }

  // A copy, the asset may be renamed meanwhile.
  const std::string path = meta->virtual_source_path;
  const std::string file = path.substr(0, path.find('#'));
  if (!may_bake || !BakeCache::IsWritable() ||
      !Engine::vfs()->FileExists(file)) {
    return std::nullopt;
  }
  const DecodedTextureData decoded = DecodeSource(path);
  if (!decoded) {
    return std::nullopt;
  }
  LOG_INFO("Baking {} ({}x{})", path, decoded.width, decoded.height);
  const auto width = static_cast<uint32_t>(decoded.width);
  const auto height = static_cast<uint32_t>(decoded.height);
  TextureImage image = BuildTextureImage(
      decoded.pixels, width, height,
      BakeOptions(PropertiesOf(*meta), width, height));
  BakeCache::Store(handle, *key, {file}, image.Serialize());
  return image;
}

bool LoadTextureAsset(AssetHandle handle) {
  AssetManager& asset_manager = Engine::asset_manager();
  const std::shared_ptr<Renderer> renderer = Engine::renderer();
  const AssetMetadata* meta = asset_manager.GetMetadata(handle);
  if (!meta) {
    return false;
  }
  meta->load_progress.store(0.1f);
  const std::string path = meta->virtual_source_path;
  const TextureAssetProperties& properties = PropertiesOf(*meta);

  SamplerProps sampler;
  if (renderer) {
    sampler = SamplerFor(properties, renderer->options().anisotropic_filtering);
  }
  std::shared_ptr<Texture> texture;
  // Compressing takes long, and a run that draws nothing only needs the size.
  const bool may_bake = renderer != nullptr;
  if (std::optional<TextureImage> image =
          LoadTextureImage(handle, may_bake)) {
    meta->load_progress.store(0.5f);
    if (renderer) {
      ScopedAssetUpload upload;
      texture = renderer->CreateTexture(
          *image, properties.IsSrgb(),
          image->FirstLevel(QualityOf(properties, renderer->options())),
          sampler);
    } else {
      const glm::uvec2 size = image->PictureSize();
      texture = MakeHeadlessTexture(path, size.x, size.y,
                                    image->has_semi_transparency);
    }
  } else {
    const DecodedTextureData decoded = DecodeSource(path);
    if (!decoded) {
      DCON_LOG_ERROR("Could not read the texture {}", path);
      return false;
    }
    meta->load_progress.store(0.5f);
    if (renderer) {
      ScopedAssetUpload upload;
      TextureProps props;
      props.width = static_cast<uint32_t>(decoded.width);
      props.height = static_cast<uint32_t>(decoded.height);
      props.image_format = properties.IsSrgb() ? VK_FORMAT_R8G8B8A8_SRGB
                                               : VK_FORMAT_R8G8B8A8_UNORM;
      props.generate_mipmaps = properties.generate_mipmaps;
      props.quality = QualityOf(properties, renderer->options());
      texture =
          renderer->CreateTexture(decoded.pixels, STBI_rgb_alpha, props,
                                  sampler);
      if (texture) {
        texture->has_semi_transparency_ = decoded.has_semi_transparency;
      }
    } else {
      texture = MakeHeadlessTexture(
          path, static_cast<uint32_t>(decoded.width),
          static_cast<uint32_t>(decoded.height), decoded.has_semi_transparency);
    }
  }
  if (!texture) {
    return false;
  }
  texture->asset_handle_ = handle;
  meta->load_progress.store(0.95f);
  asset_manager.Store<Texture>(handle, texture);
  return true;
}

}  // namespace wiesel
