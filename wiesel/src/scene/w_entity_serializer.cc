//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "scene/w_entity_serializer.h"

#include <unordered_map>

#include "scene/w_component_registry.h"
#include "scene/w_entity.h"
#include "util/w_logger.h"

namespace wiesel::entity_serializer {

// --- Serialize ---

nlohmann::json Serialize(Entity entity) {
  nlohmann::json j;

  j["uuid"] = entity.GetUUID().ToString();
  j["name"] = entity.GetName();

  // Game tags
  auto& tag_comp = entity.GetComponent<TagComponent>();
  if (!tag_comp.tags.empty()) {
    j["tags"] = tag_comp.tags;
  }

  // All components via registry
  ComponentRegistry::SerializeAll(entity, j);

  // Children (nested)
  if (entity.child_handles() && !entity.child_handles()->empty()) {
    nlohmann::json children = nlohmann::json::array();
    for (auto child_id : *entity.child_handles()) {
      Entity child{child_id, entity.GetScene()};
      children.push_back(Serialize(child));
    }
    j["children"] = children;
  }

  return j;
}

// --- Deserialize (two-phase) ---

struct EntityEntry {
  const nlohmann::json* json;
  int parent_index;
  entt::entity handle = entt::null;
};

static void Collect(const nlohmann::json& j, int parent_idx,
                    std::vector<EntityEntry>& entries) {
  int my_idx = static_cast<int>(entries.size());
  entries.push_back({&j, parent_idx, entt::null});
  if (j.contains("children") && j["children"].is_array()) {
    for (const auto& child : j["children"]) {
      Collect(child, my_idx, entries);
    }
  }
}

// Stored id of an entity, as written in the file, to the id its copy gets.
using FreshIds = std::unordered_map<std::string, urkern::UUID>;

static constexpr size_t kUuidTextLength = 36;

// Calls visit(string node) for every string under `value` until one call
// returns true, and returns whether one did.
template <typename Json, typename Visit>
static bool VisitStrings(Json& value, Visit& visit) {
  if (value.is_string()) {
    return visit(value);
  }
  if (value.is_structured()) {
    for (auto& child : value) {
      if (VisitStrings(child, visit)) {
        return true;
      }
    }
  }
  return false;
}

// The same over one entity, leaving out what is not a reference: its own id,
// and its children, which are entities of their own. Whatever else holds an
// id refers to an entity, under any key, so a component that stores one needs
// no code here.
template <typename Json, typename Visit>
static bool VisitReferences(Json& entity, Visit& visit) {
  for (auto it = entity.begin(); it != entity.end(); ++it) {
    if (it.key() == "uuid" || it.key() == "children") {
      continue;
    }
    if (VisitStrings(*it, visit)) {
      return true;
    }
  }
  return false;
}

// `entity` with every reference to an entity of the tree pointing at that
// entity's copy. Returns false, leaving `out` alone, when it has none, which
// is the common case and so costs no copy.
//
// Rewritten in the data because some references are resolved long after the
// tree is built: a constraint target, a script's entity field.
static bool RewriteReferences(const nlohmann::json& entity,
                              const FreshIds& fresh, nlohmann::json& out) {
  auto is_internal = [&fresh](const nlohmann::json& text) {
    const std::string& id = text.get_ref<const std::string&>();
    return id.size() == kUuidTextLength && fresh.contains(id);
  };
  if (!entity.is_object() || !VisitReferences(entity, is_internal)) {
    return false;
  }

  out = nlohmann::json::object();
  for (auto it = entity.begin(); it != entity.end(); ++it) {
    if (it.key() != "children") {
      out[it.key()] = *it;
    }
  }
  auto rewrite = [&fresh](nlohmann::json& text) {
    std::string& id = text.get_ref<std::string&>();
    if (id.size() == kUuidTextLength) {
      auto it = fresh.find(id);
      if (it != fresh.end()) {
        id = it->second.ToString();
      }
    }
    return false;
  };
  VisitReferences(out, rewrite);
  return true;
}

Entity Deserialize(Scene& scene, const nlohmann::json& json, EntityIds ids) {
  std::vector<EntityEntry> entries;
  Collect(json, -1, entries);

  if (entries.empty()) {
    return Entity{};
  }

  // Stored ids are only looked at to keep them, or to follow references to
  // them. A tree that stores none skips all of it.
  FreshIds fresh;
  if (ids == EntityIds::Fresh) {
    for (const auto& entry : entries) {
      std::string stored = entry.json->value("uuid", "");
      if (!stored.empty()) {
        fresh.emplace(std::move(stored), urkern::UUID::GenerateV4());
      }
    }
  }

  // Phase 1: create all entities with UUIDs and names
  for (auto& entry : entries) {
    std::string uuid_str = entry.json->value("uuid", "");
    std::string name = entry.json->value("name", "Entity");
    // Nil makes the scene generate one.
    urkern::UUID uuid;
    if (ids == EntityIds::Fresh) {
      auto it = fresh.find(uuid_str);
      if (it != fresh.end()) {
        uuid = it->second;
      }
    } else if (!uuid_str.empty()) {
      uuid = urkern::UUID::FromString(uuid_str);
    }
    Entity entity = scene.CreateEntityWithUUID(uuid, name);
    entry.handle = entity.handle();
  }

  // Phase 2: link parent-child relationships
  for (const auto& entry : entries) {
    if (entry.parent_index >= 0) {
      scene.LinkEntities(entries[entry.parent_index].handle, entry.handle,
                          false);
    }
  }

  // Phase 3: deserialize all components (all entities + hierarchy exist)
  nlohmann::json rewritten;
  for (const auto& entry : entries) {
    Entity entity{entry.handle, &scene};

    if (entry.json->contains("tags") && (*entry.json)["tags"].is_array()) {
      auto& tag_comp = entity.GetComponent<TagComponent>();
      for (const auto& t : (*entry.json)["tags"]) {
        tag_comp.AddTag(t.get<std::string>());
      }
    }

    const nlohmann::json* components = entry.json;
    if (!fresh.empty() && RewriteReferences(*entry.json, fresh, rewritten)) {
      components = &rewritten;
    }
    ComponentRegistry::DeserializeAll(entity, *components, &scene);
  }

  return Entity{entries[0].handle, &scene};
}

}  // namespace wiesel::entity_serializer
