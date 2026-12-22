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
// Created by Metehan Gezer on 05.03.2026.
//

#pragma once

#include <nlohmann/json.hpp>

#include "asset/w_asset_handle.h"
#include "scene/w_entity_serializer.h"
#include "scene/w_scene.h"
#include "w_pch.h"

namespace wiesel {

class Prefab {
 public:
  Prefab() = default;

  // Create a prefab from an existing entity (and its children)
  static bool SaveToFile(Entity entity, const std::filesystem::path& path);

  // A new instance of the prefab in a scene, returns the root entity. Every
  // entity gets a new id, see EntityIds::Fresh.
  static Entity Instantiate(Scene& target_scene, AssetHandle handle);

  // The prefab's own entities, with the ids the file stores, for editing it
  // in place. Saving them back leaves the file's ids as they were.
  static Entity LoadForEditing(Scene& target_scene, AssetHandle handle);

  // Serialize an entity subtree to JSON (used internally and by the editor)
  static nlohmann::json SerializeEntityTree(Entity entity);

  // Deserialize an entity subtree from JSON into a scene.
  static Entity DeserializeEntityTree(Scene& target_scene,
                                      const nlohmann::json& json,
                                      EntityIds ids);
};

}  // namespace wiesel