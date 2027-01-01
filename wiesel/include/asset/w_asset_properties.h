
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

#include <cstdint>
#include <glm/glm.hpp>

namespace wiesel {

// --- Texture asset properties ---

enum class TextureFilterMode : uint8_t { Nearest = 0, Linear = 1 };

enum class TextureWrapMode : uint8_t { Repeat = 0, Clamp = 1, Mirror = 2 };

enum class TextureAssetType : uint8_t {
  Default = 0,    // mipmaps - general purpose 3D textures
  NormalMap = 1,  // mipmaps - normal/height/roughness/metallic
  Sprite = 2,     // no mipmaps - UI/canvas textures, exact colors
};

enum class TextureColorSpace : uint8_t {
  Auto = 0,    // derive from the asset type
  Srgb = 1,    // VK_FORMAT_R8G8B8A8_SRGB
  Linear = 2,  // VK_FORMAT_R8G8B8A8_UNORM
};

// Whether a baked texture is stored as BC7: a quarter of the memory, and tiny
// errors in smooth gradients.
enum class TextureCompression : uint8_t {
  Auto = 0,  // unless it is a sprite, filtered as Nearest or very small
  Off = 1,
  On = 2,
};

// Resolves TextureColorSpace::Auto against the asset type: only Default
// textures carry color data, everything else holds raw linear values.
inline bool IsSrgbColorSpace(TextureColorSpace color_space,
                             TextureAssetType asset_type) {
  if (color_space == TextureColorSpace::Auto) {
    return asset_type == TextureAssetType::Default;
  }
  return color_space == TextureColorSpace::Srgb;
}

// Characters can have less detail than what is around them, or more. Each has a
// quality setting of its own.
enum class TextureGroup : uint8_t {
  Environment = 0,  // everything that is no character
  Character = 1,
};

struct TextureAssetProperties {
  TextureAssetType asset_type = TextureAssetType::Default;
  TextureColorSpace color_space = TextureColorSpace::Auto;
  TextureFilterMode filter_mode = TextureFilterMode::Linear;
  TextureWrapMode wrap_mode = TextureWrapMode::Repeat;
  bool generate_mipmaps = true;
  // Keep the finished picture in the bake cache and in an exported game,
  // instead of making it from the file on every launch.
  bool bake = true;
  TextureCompression compression = TextureCompression::Auto;
  // The longest side in exports for a kind of device, by its name, in place of
  // PlatformProfile::max_texture_size. 0 is no limit, for a picture that covers
  // a lot, such as the ground of a whole level.
  std::map<std::string, uint32_t> max_sizes;
  TextureGroup group = TextureGroup::Environment;
  glm::vec4 slice_border = {0, 0, 0, 0};  // 9-slice (L,T,R,B) in pixels

  bool IsSrgb() const { return IsSrgbColorSpace(color_space, asset_type); }
};

// --- Model asset properties ---

struct ModelAssetProperties {
  // Keep the imported model in the bake cache and in an exported game, instead
  // of importing the file on every launch.
  bool bake = true;
  // Make simplified versions to draw from afar. Off for a model whose shader
  // reads numbers out of its vertices.
  bool lods = true;
};

// --- Font asset properties ---

enum class FontAAMode : uint8_t { None = 0, Grayscale = 1 };

struct FontAssetProperties {
  FontAAMode aa_mode = FontAAMode::Grayscale;
};

// --- UIDocument asset properties ---

enum class UIVariableType : uint8_t {
  Int = 0,
  Float = 1,
  String = 2,
  Bool = 3,
};

enum class UIVariableMode : uint8_t {
  TwoWay = 0,
  ReadOnly = 1,
};

struct UIVariableDecl {
  std::string name;
  UIVariableType type = UIVariableType::Int;
  UIVariableMode mode = UIVariableMode::ReadOnly;
  // Default value stored as string, converted at registration time
  std::string default_value = "0";
};

struct UIDocumentAssetProperties {
  std::vector<UIVariableDecl> variables;
  std::vector<std::string> events;  // Event names (data-event-click="name")
};

}  // namespace wiesel