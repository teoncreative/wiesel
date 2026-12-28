//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "scene/w_scene_serializer.h"

#include "scene/w_component_registry.h"
#include "scene/w_component_serializer.h"
#include "scene/w_entity.h"
#include "scene/w_entity_serializer.h"
#include "util/w_json_cache.h"
#include "util/w_logger.h"

namespace wiesel::scene_serializer {

static constexpr int kCurrentSceneVersion = 3;

// --- Serialize (V2: nested format via EntitySerializer) ---

std::string SerializeToString(Scene& scene) {
  nlohmann::json root;
  root["version"] = kCurrentSceneVersion;

  nlohmann::json entities = nlohmann::json::array();
  for (auto entity_id : scene.GetSceneHierarchy()) {
    Entity entity{entity_id, &scene};

    // Only serialize root entities - children are nested inside
    if (entity.GetParent()) {
      continue;
    }

    entities.push_back(entity_serializer::Serialize(entity));
  }
  root["entities"] = entities;

  // Scene-level properties
  if (scene.GetSkyboxAsset().IsValid()) {
    root["skybox"] = scene.GetSkyboxAsset().ToString();
  }
  if (const SceneFog& fog = scene.GetFog(); fog != SceneFog{}) {
    root["fog"] = {{"color", SerializeUtil::Vec3(fog.color)},
                   {"density", fog.density},
                   {"height", fog.height},
                   {"softness", fog.softness},
                   {"noise_size", fog.noise_size},
                   {"noise_strength", fog.noise_strength},
                   {"drift", SerializeUtil::Vec3(fog.drift)},
                   {"max_opacity", fog.max_opacity}};
  }
  if (scene.GetCursorSetAsset().IsValid()) {
    root["cursor_set"] = scene.GetCursorSetAsset().ToString();
  }
  if (scene.GetKeepAssetsLoaded()) {
    root["keep_assets_loaded"] = true;
  }
  if (scene.GetPreloadAssets()) {
    root["preload_assets"] = true;
  }

  return root.dump(2);
}

// --- V1 deserialization (flat format with parent references) ---

static bool DeserializeV1(Scene& scene, const nlohmann::json& root) {
  // First pass: create all entities
  std::unordered_map<urkern::UUID, entt::entity> uuid_map;
  for (const nlohmann::json& ej : root["entities"]) {
    std::string uuid_str = ej.value("uuid", "");
    std::string name = ej.value("name", "Entity");
    urkern::UUID uuid = urkern::UUID::FromString(uuid_str);
    Entity entity = scene.CreateEntityWithUUID(uuid, name);
    uuid_map[uuid] = entity.handle();
  }

  // Second pass: deserialize components
  for (const nlohmann::json& ej : root["entities"]) {
    urkern::UUID uuid = urkern::UUID::FromString(ej.value("uuid", ""));
    auto it = uuid_map.find(uuid);
    if (it == uuid_map.end()) {
      continue;
    }
    Entity entity{it->second, &scene};
    if (ej.contains("tags") && ej["tags"].is_array()) {
      auto& tc = entity.GetComponent<TagComponent>();
      for (const auto& t : ej["tags"]) {
        tc.AddTag(t.get<std::string>());
      }
    }
    ComponentRegistry::DeserializeAll(entity, ej, &scene);
  }

  // Third pass: link hierarchy
  for (const nlohmann::json& ej : root["entities"]) {
    if (ej.contains("parent") && ej["parent"].is_string()) {
      urkern::UUID parent_uuid = urkern::UUID::FromString(ej["parent"].get<std::string>());
      urkern::UUID child_uuid = urkern::UUID::FromString(ej["uuid"].get<std::string>());
      auto pi = uuid_map.find(parent_uuid);
      auto ci = uuid_map.find(child_uuid);
      if (pi != uuid_map.end() && ci != uuid_map.end()) {
        scene.LinkEntities(pi->second, ci->second, false);
      }
    }
  }
  return true;
}

// --- V2 deserialization (nested format via EntitySerializer) ---

static bool DeserializeV2(Scene& scene, const nlohmann::json& root) {
  for (const nlohmann::json& entity_tree : root["entities"]) {
    entity_serializer::Deserialize(scene, entity_tree, EntityIds::Keep);
  }
  return true;
}

// --- Entry point ---

bool DeserializeFromString(Scene& scene, const std::string& json_str) {
  nlohmann::json root;
  try {
    root = nlohmann::json::parse(json_str);
  } catch (const nlohmann::json::parse_error& e) {
    LOG_ERROR("Failed to parse scene JSON: {}", e.what());
    return false;
  }
  return Deserialize(scene, root);
}

bool DeserializeFromFile(Scene& scene, const std::string& virtual_path) {
  std::shared_ptr<const nlohmann::json> root = json_cache::Get(virtual_path);
  if (!root) {
    return false;
  }
  return Deserialize(scene, *root);
}

bool Deserialize(Scene& scene, const nlohmann::json& root) {
  if (!root.contains("entities") || !root["entities"].is_array()) {
    LOG_ERROR("Scene file missing 'entities' array");
    return false;
  }

  // Scene-level properties
  if (root.contains("skybox") && root["skybox"].is_string()) {
    std::string s = root["skybox"].get<std::string>();
    if (!s.empty()) {
      auto h = AssetHandle::FromString(s);
      scene.RequestAsset(h);
      scene.SetSkyboxAsset(h);
    }
  }
  scene.GetFog() = {};
  if (root.contains("fog") && root["fog"].is_object()) {
    const nlohmann::json& saved = root["fog"];
    SceneFog& fog = scene.GetFog();
    fog.color = SerializeUtil::Vec3(saved.value("color", nlohmann::json()),
                                    fog.color);
    fog.density = saved.value("density", fog.density);
    fog.height = saved.value("height", fog.height);
    fog.softness = saved.value("softness", fog.softness);
    fog.noise_size = saved.value("noise_size", fog.noise_size);
    fog.noise_strength = saved.value("noise_strength", fog.noise_strength);
    fog.drift = SerializeUtil::Vec3(saved.value("drift", nlohmann::json()),
                                    fog.drift);
    fog.max_opacity = saved.value("max_opacity", fog.max_opacity);
  }
  if (root.contains("cursor_set") && root["cursor_set"].is_string()) {
    std::string s = root["cursor_set"].get<std::string>();
    if (!s.empty()) {
      auto h = AssetHandle::FromString(s);
      scene.RequestAsset(h);
      scene.SetCursorSetAsset(h);
    }
  }
  scene.SetKeepAssetsLoaded(root.value("keep_assets_loaded", false));
  scene.SetPreloadAssets(root.value("preload_assets", false));

  int version = root.value("version", 1);
  if (version < 2) {
    LOG_WARN("Scene uses legacy V1 format - resave to upgrade to V{}",
             kCurrentSceneVersion);
  } else if (version < kCurrentSceneVersion) {
    LOG_WARN("Scene uses V{} format - resave to upgrade to V{}", version,
             kCurrentSceneVersion);
  }
  bool ok = (version >= 2) ? DeserializeV2(scene, root)
                           : DeserializeV1(scene, root);

  if (ok) {
    LOG_INFO("Scene deserialized (v{}): {} entities", version,
             root["entities"].size());
  }
  return ok;
}

}  // namespace wiesel
