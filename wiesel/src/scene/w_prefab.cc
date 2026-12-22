//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "scene/w_prefab.h"

#include "asset/w_asset_manager.h"
#include "scene/w_entity_serializer.h"
#include "util/w_json_cache.h"
#include "util/w_logger.h"
#include "util/w_vfs.h"
#include "w_engine.h"

namespace wiesel {

nlohmann::json Prefab::SerializeEntityTree(Entity entity) {
  nlohmann::json root;
  root["prefab_version"] = 1;
  root["root"] = entity_serializer::Serialize(entity);
  return root;
}

Entity Prefab::DeserializeEntityTree(Scene& target_scene,
                                     const nlohmann::json& json,
                                     EntityIds ids) {
  if (json.contains("root")) {
    return entity_serializer::Deserialize(target_scene, json["root"], ids);
  }
  // If no wrapper, treat the json itself as the entity tree
  return entity_serializer::Deserialize(target_scene, json, ids);
}

bool Prefab::SaveToFile(Entity entity, const std::filesystem::path& path) {
  nlohmann::json j = SerializeEntityTree(entity);

  std::filesystem::create_directories(path.parent_path());

  std::ofstream file(path);
  if (!file.is_open()) {
    LOG_ERROR("Failed to save prefab to: {}", path.string());
    return false;
  }

  file << j.dump(2);
  LOG_INFO("Prefab saved to: {}", path.string());
  return true;
}

static Entity Load(Scene& target_scene, AssetHandle handle, EntityIds ids) {
  if (!handle.IsValid()) {
    LOG_ERROR("Prefab: invalid asset handle");
    return Entity{};
  }

  const auto* meta = Engine::asset_manager().GetMetadata(handle);
  if (!meta) {
    LOG_ERROR("Prefab: asset not found: {}", handle.ToString());
    return Entity{};
  }

  // Cached, because instantiating is the common case and it used to reopen and
  // reparse the file every time. A rope of twenty segments paid for twenty
  // parses of one document that never changed between them.
  std::shared_ptr<const nlohmann::json> j =
      json_cache::Get(meta->virtual_source_path);
  if (!j) {
    return Entity{};
  }

  return Prefab::DeserializeEntityTree(target_scene, *j, ids);
}

Entity Prefab::Instantiate(Scene& target_scene, AssetHandle handle) {
  return Load(target_scene, handle, EntityIds::Fresh);
}

Entity Prefab::LoadForEditing(Scene& target_scene, AssetHandle handle) {
  return Load(target_scene, handle, EntityIds::Keep);
}

}  // namespace wiesel
