
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "rendering/w_material.h"

#include "asset/w_asset_manager.h"
#include "w_engine.h"

namespace wiesel {

// --- TextureSlot ---

bool TextureSlot::Resolve(std::shared_ptr<Texture>& out) const {
  if (!handle.IsValid()) {
    out = cached;
    return false;
  }

  uint32_t current = Engine::asset_manager().GetVersion(handle);
  if (resolved_version != current) {
    auto old = cached;
    cached = Engine::asset_manager().Get<Texture>(handle);
    resolved_version = current;
    out = cached;
    return old != cached;  // true if texture actually changed
  }

  if (!cached) {
    // Nothing else loads a texture that only a material refers to. The
    // version bump on arrival brings it in through the branch above.
    Engine::asset_manager().GetOrStartLoad<Texture>(handle);
  }
  out = cached;
  return false;
}

// --- Material ---

Material::Material() {
  InitDefaults();
}

Material::~Material() {}

void Material::InitDefaults() {
  properties["color_tint"] = glm::vec4(1.0f, 1.0f, 1.0f, 1.0f);
  properties["roughness"] = 0.5f;
  properties["metallic"] = 0.0f;
  properties["specular"] = 0.5f;
  properties["shader_params"] = glm::vec4(0.0f);
}

void Material::SetProperty(const std::string& name,
                           MaterialPropertyValue value) {
  properties[name] = std::move(value);
  MarkDirty();
}

MaterialPropertyValue Material::GetProperty(const std::string& name) const {
  auto it = properties.find(name);
  if (it != properties.end()) {
    return it->second;
  }
  return 0.0f;  // default
}

bool Material::HasProperty(const std::string& name) const {
  return properties.contains(name);
}

void Material::EnableFeature(const MaterialFeature& feature) {
  enabled_features.insert(feature.name);
  // Add feature's default properties if not already set
  for (const auto& prop : feature.properties) {
    if (!HasProperty(prop.name)) {
      SetProperty(prop.name, prop.default_value);
    }
  }
}

void Material::DisableFeature(const std::string& feature_name) {
  enabled_features.erase(feature_name);
}

bool Material::HasFeature(const std::string& feature_name) const {
  return enabled_features.contains(feature_name);
}

std::vector<std::string> Material::GetShaderDefines() const {
  std::vector<std::string> defines;
  // Map feature names to their shader defines
  static const std::unordered_map<std::string, std::string> feature_defines = {
      {"Emission", "FEATURE_EMISSION"},
      {"AlphaClip", "FEATURE_ALPHA_CLIP"},
  };
  for (const auto& feature : enabled_features) {
    auto it = feature_defines.find(feature);
    if (it != feature_defines.end()) {
      defines.push_back(it->second);
    }
  }
  return defines;
}

glm::vec4 Material::GetColorTint() const {
  auto it = properties.find("color_tint");
  if (it != properties.end() && std::holds_alternative<glm::vec4>(it->second)) {
    return std::get<glm::vec4>(it->second);
  }
  return glm::vec4(1.0f);
}

float Material::GetRoughness() const {
  auto it = properties.find("roughness");
  if (it != properties.end() && std::holds_alternative<float>(it->second)) {
    return std::get<float>(it->second);
  }
  return 0.5f;
}

float Material::GetMetallic() const {
  auto it = properties.find("metallic");
  if (it != properties.end() && std::holds_alternative<float>(it->second)) {
    return std::get<float>(it->second);
  }
  return 0.0f;
}

float Material::GetSpecular() const {
  auto it = properties.find("specular");
  if (it != properties.end() && std::holds_alternative<float>(it->second)) {
    return std::get<float>(it->second);
  }
  return 0.5f;
}

void Material::SetColorTint(const glm::vec4& color) {
  properties["color_tint"] = color;
  MarkDirty();
}

void Material::SetRoughness(float value) {
  properties["roughness"] = value;
  MarkDirty();
}

void Material::SetMetallic(float value) {
  properties["metallic"] = value;
  MarkDirty();
}

void Material::SetSpecular(float value) {
  properties["specular"] = value;
  MarkDirty();
}

glm::vec4 Material::GetShaderParams() const {
  auto it = properties.find("shader_params");
  if (it != properties.end() && std::holds_alternative<glm::vec4>(it->second)) {
    return std::get<glm::vec4>(it->second);
  }
  return glm::vec4(0.0f);
}

void Material::SetShaderParams(const glm::vec4& params) {
  properties["shader_params"] = params;
  MarkDirty();
}

std::array<const TextureSlot*, kMaterialTextureCount>
Material::GetTextureSlots() const {
  return {&base_texture, &normal_map,    &specular_map, &height_map,
          &albedo_map,   &roughness_map, &metallic_map, &opacity_map};
}

void Material::ResolveTextures() {
  for (const TextureSlot* slot : GetTextureSlots()) {
    std::shared_ptr<Texture> texture;
    if (slot->Resolve(texture)) {
      texture_version++;
    }
  }
}

uint32_t Material::GetTextureFlags() const {
  uint32_t flags = 0;
  auto add = [&flags](const TextureSlot& slot, uint32_t bit) {
    if (slot.cached) {
      flags |= bit;
    }
  };
  add(base_texture, MaterialFlagHasTexture);
  add(normal_map, MaterialFlagHasNormalMap);
  add(specular_map, MaterialFlagHasSpecularMap);
  add(height_map, MaterialFlagHasHeightMap);
  add(albedo_map, MaterialFlagHasAlbedoMap);
  add(roughness_map, MaterialFlagHasRoughnessMap);
  add(metallic_map, MaterialFlagHasMetallicMap);
  add(opacity_map, MaterialFlagHasOpacityMap);
  return flags;
}

bool Material::IsTransparent() const {
  if (transparent || opacity_map.cached) {
    return true;
  }
  const TextureSlot& color = base_texture.cached ? base_texture : albedo_map;
  return color.cached && color.cached->has_semi_transparency_;
}

nlohmann::json Material::Serialize() const {
  nlohmann::json j;
  j["version"] = 1;
  j["name"] = name;
  j["color_tint"] = {GetColorTint().x, GetColorTint().y, GetColorTint().z,
                     GetColorTint().w};
  j["roughness"] = GetRoughness();
  j["metallic"] = GetMetallic();
  j["specular"] = GetSpecular();

  // Serialize texture references as asset handles
  nlohmann::json textures;
  auto serialize_tex = [&](const char* key, const TextureSlot& slot) {
    if (slot.HasTexture()) {
      textures[key] = slot.handle.ToString();
    }
  };
  serialize_tex("diffuse", base_texture);
  serialize_tex("normal", normal_map);
  serialize_tex("specular_map", specular_map);
  serialize_tex("height", height_map);
  serialize_tex("albedo", albedo_map);
  serialize_tex("opacity", opacity_map);
  serialize_tex("roughness_map", roughness_map);
  serialize_tex("metallic_map", metallic_map);
  if (!textures.empty()) {
    j["textures"] = textures;
  }

  if (double_sided) {
    j["double_sided"] = true;
  }
  if (transparent) {
    j["transparent"] = true;
  }

  if (surface_shader.IsValid()) {
    j["shader"] = surface_shader.ToString();
  }
  glm::vec4 shader_params = GetShaderParams();
  if (shader_params != glm::vec4(0.0f)) {
    j["shader_params"] = {shader_params.x, shader_params.y, shader_params.z,
                          shader_params.w};
  }

  if (!enabled_features.empty()) {
    j["features"] = nlohmann::json::array();
    for (const auto& f : enabled_features) {
      j["features"].push_back(f);
    }
  }

  return j;
}

std::shared_ptr<Material> Material::Deserialize(const nlohmann::json& j) {
  auto mat = std::make_shared<Material>();
  mat->name = j.value("name", "");

  if (j.contains("color_tint") && j["color_tint"].is_array() &&
      j["color_tint"].size() >= 4) {
    mat->SetColorTint(glm::vec4(j["color_tint"][0], j["color_tint"][1],
                                j["color_tint"][2], j["color_tint"][3]));
  }
  if (j.contains("roughness")) {
    mat->SetRoughness(j["roughness"].get<float>());
  }
  if (j.contains("metallic")) {
    mat->SetMetallic(j["metallic"].get<float>());
  }
  if (j.contains("specular")) {
    mat->SetSpecular(j["specular"].get<float>());
  }

  // Deserialize texture handles
  if (j.contains("textures") && j["textures"].is_object()) {
    auto& texj = j["textures"];
    auto load_tex = [&](const char* key, TextureSlot& slot) {
      if (texj.contains(key)) {
        std::string val = texj[key].get<std::string>();
        // Try as asset handle first, then as VFS path
        AssetHandle h = AssetHandle::FromString(val);
        if (!h.IsValid()) {
          h = Engine::asset_manager().FindBySourcePath(val);
        }
        if (h.IsValid()) {
          slot = TextureSlot(h);
        }
      }
    };
    load_tex("diffuse", mat->base_texture);
    load_tex("normal", mat->normal_map);
    load_tex("specular_map", mat->specular_map);
    load_tex("height", mat->height_map);
    load_tex("albedo", mat->albedo_map);
    load_tex("roughness_map", mat->roughness_map);
    load_tex("metallic_map", mat->metallic_map);
    load_tex("opacity", mat->opacity_map);
  }

  mat->double_sided = j.value("double_sided", false);
  mat->transparent = j.value("transparent", false);

  mat->surface_shader = AssetHandle::FromString(j.value("shader", ""));
  if (j.contains("shader_params") && j["shader_params"].is_array() &&
      j["shader_params"].size() >= 4) {
    mat->SetShaderParams(
        glm::vec4(j["shader_params"][0], j["shader_params"][1],
                  j["shader_params"][2], j["shader_params"][3]));
  }

  if (j.contains("features") && j["features"].is_array()) {
    for (const auto& f : j["features"]) {
      mat->enabled_features.insert(f.get<std::string>());
    }
  }

  return mat;
}

void Material::Set(std::shared_ptr<Material> material,
                   AssetHandle texture_handle, TextureType type) {
  TextureSlot slot(texture_handle);
  switch (type) {
    case TextureTypeNone:
      break;
    case TextureTypeDiffuse:
      material->base_texture = slot;
      break;
    case TextureTypeSpecular:
      material->specular_map = slot;
      break;
    case TextureTypeAmbient:
      break;
    case TextureTypeEmissive:
      break;
    case TextureTypeHeight:
      material->height_map = slot;
      break;
    case TextureTypeNormals:
      material->normal_map = slot;
      break;
    case TextureTypeShininess:
      break;
    case TextureTypeOpacity:
      material->opacity_map = slot;
      break;
    case TextureTypeDisplacement:
      break;
    case TextureTypeLightmap:
      break;
    case TextureTypeReflection:
      break;
    case TextureTypeBaseColor:
      material->albedo_map = slot;
      break;
    case TextureTypeNormalCamera:
      material->normal_map = slot;
      break;
    case TextureTypeEmissionColor:
      break;
    case TextureTypeMetalness:
      material->metallic_map = slot;
      break;
    case TextureTypeDiffuseRoughness:
      material->roughness_map = slot;
      break;
    case TextureTypeAmbientOcclusion:
      break;
    case TextureTypeSheen:
      break;
    case TextureTypeClearcoat:
      break;
    case TextureTypeTransmission:
      break;
  }
  material->MarkDirty();
}

// --- MaterialInstance ---

std::shared_ptr<Material> MaterialInstance::GetBaseMaterial() const {
  if (!base_material_handle.IsValid()) {
    return nullptr;
  }
  return Engine::asset_manager().Get<Material>(base_material_handle);
}

void MaterialInstance::SetBaseMaterial(AssetHandle handle) {
  base_material_handle = handle;
  resolved_dirty_ = true;
}

MaterialPropertyValue MaterialInstance::GetEffectiveProperty(
    const std::string& name) const {
  auto it = overrides.find(name);
  if (it != overrides.end()) {
    return it->second;
  }
  auto base = GetBaseMaterial();
  if (base) {
    return base->GetProperty(name);
  }
  return 0.0f;
}

float MaterialInstance::GetEffectiveFloat(const std::string& name) const {
  auto val = GetEffectiveProperty(name);
  if (std::holds_alternative<float>(val)) {
    return std::get<float>(val);
  }
  return 0.0f;
}

glm::vec4 MaterialInstance::GetEffectiveVec4(const std::string& name) const {
  auto val = GetEffectiveProperty(name);
  if (std::holds_alternative<glm::vec4>(val)) {
    return std::get<glm::vec4>(val);
  }
  return glm::vec4(1.0f);
}

const MaterialInstance::ResolvedProps& MaterialInstance::GetResolvedProps()
    const {
  if (!resolved_dirty_) {
    return resolved_;
  }
  resolved_.color_tint = GetEffectiveVec4("color_tint");
  resolved_.roughness = GetEffectiveFloat("roughness");
  resolved_.metallic = GetEffectiveFloat("metallic");
  resolved_.specular = GetEffectiveFloat("specular");
  float ac = GetEffectiveFloat("alpha_cutoff");
  resolved_.alpha_cutoff = (ac <= 0.0f) ? 0.5f : ac;
  resolved_.shader_params = GetShaderParams();
  resolved_dirty_ = false;
  return resolved_;
}

void MaterialInstance::SyncBase(const Material* base) {
  uint32_t version = base ? base->version : 0;
  if (base != synced_base_ || version != synced_base_version_) {
    synced_base_ = base;
    synced_base_version_ = version;
    resolved_dirty_ = true;
  }
}

glm::vec4 MaterialInstance::GetShaderParams() const {
  // Zero when neither the entity nor its material sets them.
  MaterialPropertyValue value = GetEffectiveProperty("shader_params");
  if (std::holds_alternative<glm::vec4>(value)) {
    return std::get<glm::vec4>(value);
  }
  return glm::vec4(0.0f);
}

void MaterialInstance::SetShaderParams(const glm::vec4& params) {
  SetOverride("shader_params", params);
}

void MaterialInstance::SetOverride(const std::string& name,
                                   MaterialPropertyValue value) {
  overrides[name] = std::move(value);
  resolved_dirty_ = true;
}

void MaterialInstance::ClearOverride(const std::string& name) {
  overrides.erase(name);
  resolved_dirty_ = true;
}

bool MaterialInstance::HasOverride(const std::string& name) const {
  return overrides.contains(name);
}

glm::vec4 MaterialInstance::GetColorTint() const {
  return GetEffectiveVec4("color_tint");
}

float MaterialInstance::GetRoughness() const {
  return GetEffectiveFloat("roughness");
}

float MaterialInstance::GetMetallic() const {
  return GetEffectiveFloat("metallic");
}

float MaterialInstance::GetSpecular() const {
  return GetEffectiveFloat("specular");
}

void MaterialInstance::SetColorTint(const glm::vec4& color) {
  overrides["color_tint"] = color;
  resolved_dirty_ = true;
}

void MaterialInstance::SetRoughness(float value) {
  overrides["roughness"] = value;
  resolved_dirty_ = true;
}

void MaterialInstance::SetMetallic(float value) {
  overrides["metallic"] = value;
  resolved_dirty_ = true;
}

void MaterialInstance::SetSpecular(float value) {
  overrides["specular"] = value;
  resolved_dirty_ = true;
}

}  // namespace wiesel