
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

#include <variant>

#include <nlohmann/json.hpp>

#include "asset/w_asset_handle.h"
#include "rendering/w_texture.h"
#include "util/w_color.h"
#include "util/w_utils.h"
#include "w_pch.h"

namespace wiesel {
static constexpr int kMaterialTextureCount = 8;

// --- Material Property System ---
// Core property names (serialized to .wmat files):
//   "color_tint"  (vec4)  - base color multiplier
//   "roughness"   (float) - surface roughness 0-1
//   "metallic"    (float) - metallic factor 0-1
//   "specular"    (float) - specular intensity 0-1
// Feature property names:
//   "emission_color"    (vec4)  - emission color (Emission feature)
//   "emission_strength" (float) - emission intensity (Emission feature)
//   "alpha_cutoff"      (float) - alpha clip threshold (AlphaClip feature)

enum class MaterialPropertyType { Float, Vec2, Vec3, Vec4, Texture, Bool, Int };

using MaterialPropertyValue =
    std::variant<float, glm::vec2, glm::vec3, glm::vec4,
                 std::shared_ptr<Texture>, bool, int32_t>;

struct MaterialProperty {
  MaterialProperty() = default;

  MaterialProperty(std::string name, std::string display_name,
                   MaterialPropertyType type,
                   MaterialPropertyValue default_value, float min_value = 0.0f,
                   float max_value = 1.0f)
      : name(std::move(name)),
        display_name(std::move(display_name)),
        type(type),
        default_value(std::move(default_value)),
        min_value(min_value),
        max_value(max_value) {}

  std::string name;
  std::string display_name;  // for editor UI
  MaterialPropertyType type = MaterialPropertyType::Float;
  MaterialPropertyValue default_value = 0.0f;
  float min_value = 0.0f;  // for float/int slider range
  float max_value = 1.0f;
};

// --- Material Features ---

struct MaterialFeature {
  MaterialFeature() = default;

  MaterialFeature(std::string name, std::string define_name,
                  std::vector<MaterialProperty> properties)
      : name(std::move(name)),
        define_name(std::move(define_name)),
        properties(std::move(properties)) {}

  std::string name;         // e.g. "Emission"
  std::string define_name;  // e.g. "FEATURE_EMISSION" - used for shader #ifdef
  std::vector<MaterialProperty> properties;  // feature-specific defaults
};

// Built-in feature registry
namespace MaterialFeatures {
inline MaterialFeature Emission() {
  return {"Emission",
          "FEATURE_EMISSION",
          {
              {"emission_color", "Emission Color", MaterialPropertyType::Vec4,
               glm::vec4(0.0f, 0.0f, 0.0f, 1.0f)},
              {"emission_strength", "Emission Strength",
               MaterialPropertyType::Float, 1.0f, 0.0f, 10.0f},
          }};
}

inline MaterialFeature AlphaClip() {
  return {"AlphaClip",
          "FEATURE_ALPHA_CLIP",
          {
              {"alpha_cutoff", "Alpha Cutoff", MaterialPropertyType::Float,
               0.5f, 0.0f, 1.0f},
          }};
}
}  // namespace MaterialFeatures

// --- Texture Slot ---
// Holds an AssetHandle + lazily-resolved cached pointer.
// Cache is invalidated when the asset's version changes (e.g. on reload).

class AssetManager;

struct TextureSlot {
  AssetHandle handle;
  mutable std::shared_ptr<Texture> cached;
  mutable uint32_t resolved_version = 0;

  TextureSlot() = default;

  explicit TextureSlot(AssetHandle h) : handle(h) {}

  // Resolve the handle to a Texture pointer.
  // Returns true if the texture changed since last resolve (triggers descriptor rebuild).
  bool Resolve(std::shared_ptr<Texture>& out) const;

  // Check if the slot has a valid handle assigned.
  bool HasTexture() const { return handle.IsValid(); }

  // Clear the slot.
  void Clear() {
    handle = {};
    cached.reset();
    resolved_version = 0;
  }
};

// --- Material ---

struct Material {
  Material();
  ~Material();

  std::string name;
  AssetHandle asset_handle;  // handle in AssetManager (set during registration)
  uint32_t version = 0;      // bumped when textures/properties change
  // Bumped when a slot resolves to another texture. Renderers sharing this
  // material compare it to tell that their descriptors are stale.
  uint32_t texture_version = 0;

  void MarkDirty() { version++; }

  // Texture slots - hold AssetHandles with lazy-resolved cached pointers
  TextureSlot base_texture;
  TextureSlot normal_map;
  TextureSlot specular_map;
  TextureSlot height_map;
  TextureSlot albedo_map;
  TextureSlot roughness_map;
  TextureSlot metallic_map;
  TextureSlot opacity_map;

  // Material properties (scalar/vector values)
  std::unordered_map<std::string, MaterialPropertyValue> properties;

  bool double_sided = false;  // disable backface culling for this material
  // Blend in the transparent pass even without a translucent texture. For
  // materials faded by tint alpha or by a surface shader.
  bool transparent = false;

  // A .wshader asset whose surface() function edits what the mesh passes
  // draw. Its per-entity input is the "shader_params" property.
  AssetHandle surface_shader;

  // The slots in descriptor binding order (binding = index + 1).
  std::array<const TextureSlot*, kMaterialTextureCount> GetTextureSlots() const;

  // Resolves every slot. A texture that is not in memory yet starts loading
  // and shows up in a later call.
  void ResolveTextures();

  // MaterialTextureFlag bits for the slots that hold a loaded texture right
  // now. Goes to the shaders per instance, so what a mesh samples follows the
  // material it is drawn with.
  uint32_t GetTextureFlags() const;

  // True when the material blends: a color texture with partial alpha, or an
  // opacity map. Such meshes go to the transparent pass.
  bool IsTransparent() const;

  // Active features
  std::set<std::string> enabled_features;

  // Set/get typed properties
  void SetProperty(const std::string& name, MaterialPropertyValue value);
  MaterialPropertyValue GetProperty(const std::string& name) const;
  bool HasProperty(const std::string& name) const;

  // Feature management
  void EnableFeature(const MaterialFeature& feature);
  void DisableFeature(const std::string& feature_name);
  bool HasFeature(const std::string& feature_name) const;

  // Get shader defines from enabled features
  std::vector<std::string> GetShaderDefines() const;

  // Convenience accessors for common PBR properties
  glm::vec4 GetColorTint() const;
  float GetRoughness() const;
  float GetMetallic() const;
  float GetSpecular() const;

  void SetColorTint(const glm::vec4& color);
  void SetRoughness(float value);
  void SetMetallic(float value);
  void SetSpecular(float value);

  // Default input of the surface shader, for entities that set none.
  glm::vec4 GetShaderParams() const;
  void SetShaderParams(const glm::vec4& params);

  // Initialize with default PBR properties
  void InitDefaults();

  // Serialize/deserialize to/from JSON
  nlohmann::json Serialize() const;
  static std::shared_ptr<Material> Deserialize(const nlohmann::json& j);

  static void Set(std::shared_ptr<Material> material,
                  AssetHandle texture_handle, TextureType type);
};

// --- Material Instance ---
// Per-entity overrides on top of a base Material

struct MaterialInstance {
  AssetHandle base_material_handle;  // references a Material asset
  std::unordered_map<std::string, MaterialPropertyValue> overrides;

  // Cached resolved values for the hot render path. Populated on first
  // access; invalidated by every mutation through the public setters.
  // Code paths that bypass the setters (direct `overrides[...] = ...` or
  // base-material edits) must call InvalidateResolvedProps() manually.
  struct ResolvedProps {
    glm::vec4 color_tint{1.0f};
    float roughness = 0.5f;
    float metallic = 0.0f;
    float specular = 0.5f;
    float alpha_cutoff = 0.5f;
    glm::vec4 shader_params{0.0f};
  };

  std::shared_ptr<Material> GetBaseMaterial() const;
  void SetBaseMaterial(AssetHandle handle);

  MaterialPropertyValue GetEffectiveProperty(const std::string& name) const;
  float GetEffectiveFloat(const std::string& name) const;
  glm::vec4 GetEffectiveVec4(const std::string& name) const;

  // One map-lookup-free pass over color_tint / roughness / metallic /
  // specular / alpha_cutoff. Use this instead of four separate
  // GetEffective* calls in per-entity hot paths.
  const ResolvedProps& GetResolvedProps() const;
  void InvalidateResolvedProps() { resolved_dirty_ = true; }

  // Tells the instance which material it draws on this frame. Edits to that
  // material, or another object taking its place, drop the cached values.
  void SyncBase(const Material* base);

  void SetOverride(const std::string& name, MaterialPropertyValue value);
  void ClearOverride(const std::string& name);
  bool HasOverride(const std::string& name) const;

  // Per-entity input of the material's surface shader.
  glm::vec4 GetShaderParams() const;
  void SetShaderParams(const glm::vec4& params);

  glm::vec4 GetColorTint() const;
  float GetRoughness() const;
  float GetMetallic() const;
  float GetSpecular() const;

  void SetColorTint(const glm::vec4& color);
  void SetRoughness(float value);
  void SetMetallic(float value);
  void SetSpecular(float value);

 private:
  mutable ResolvedProps resolved_{};
  mutable bool resolved_dirty_ = true;
  const Material* synced_base_ = nullptr;
  uint32_t synced_base_version_ = 0;
};

}  // namespace wiesel
