//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//
#include "scene/w_component_registry.h"

namespace wiesel {

namespace {

std::deque<ComponentType>& Types() {
  static std::deque<ComponentType> types;
  return types;
}

}  // namespace

reflect::TypeHandle ComponentType::Reflection() const {
  return reflect::FindType(type_name);
}

void ComponentRegistry::Install(ComponentType type) {
  Types().push_back(std::move(type));
}

std::string ComponentRegistry::ShortName(std::string_view qualified) {
  size_t scope = qualified.rfind("::");
  return std::string(scope == std::string_view::npos
                         ? qualified
                         : qualified.substr(scope + 2));
}

const std::deque<ComponentType>& ComponentRegistry::All() {
  return Types();
}

const ComponentType* ComponentRegistry::Find(std::string_view key) {
  for (const ComponentType& type : Types()) {
    if (type.key == key) {
      return &type;
    }
  }
  return nullptr;
}

const ComponentType* ComponentRegistry::FindByTypeName(
    std::string_view type_name) {
  for (const ComponentType& type : Types()) {
    if (type.type_name == type_name) {
      return &type;
    }
  }
  return nullptr;
}

const ComponentType* ComponentRegistry::FindById(entt::id_type type_id) {
  for (const ComponentType& type : Types()) {
    if (type.type_id == type_id) {
      return &type;
    }
  }
  return nullptr;
}

void ComponentRegistry::SerializeAll(Entity& entity, nlohmann::json& out) {
  for (const ComponentType& type : Types()) {
    if (!type.in_entity_header && type.has(entity)) {
      out[type.key] = type.save(entity);
    }
  }
}

void ComponentRegistry::DeserializeAll(Entity& entity, const nlohmann::json& in,
                                       Scene* scene) {
  for (const ComponentType& type : Types()) {
    if (type.in_entity_header) {
      continue;
    }
    auto saved = in.find(type.key);
    if (saved != in.end()) {
      type.load(entity, *saved, scene);
    }
  }
}

std::optional<nlohmann::json> ComponentRegistry::Serialize(
    Entity& entity, const ComponentType& type) {
  if (!type.has(entity)) {
    return std::nullopt;
  }
  return type.save(entity);
}

void ComponentRegistry::Restore(Entity& entity, const ComponentType& type,
                                const std::optional<nlohmann::json>& saved,
                                Scene* scene) {
  if (!type.always_present) {
    type.remove(entity);
  }
  if (saved) {
    type.load(entity, *saved, scene);
  }
}

}  // namespace wiesel
