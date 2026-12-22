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

#include <deque>
#include <entt/entt.hpp>
#include <functional>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/w_reflect_facade.h"
#include "scene/w_entity.h"

namespace wiesel {

class Scene;

// One component type as the engine knows it: how to find it on an entity, add
// and remove it, and read and write its saved form. Scene files, prefabs, the
// editor, scripts and undo all go through these, so a component is described
// once. Its reflected fields, where it has any, hang off the same entry.
struct ComponentType {
  // Key in scene and prefab files, e.g. "Camera".
  std::string key;
  // The C++ type's name, e.g. "CameraComponent". Also what scripts and
  // reflection know it by.
  std::string type_name;
  entt::id_type type_id = 0;
  // Every entity has one, so it is never added or removed (Transform, Tag).
  bool always_present = false;
  // Written by the entity serializer itself, beside the uuid, instead of
  // under `key` (Tag: the name and tags). SerializeAll and DeserializeAll
  // leave these out.
  bool in_entity_header = false;

  bool (*has)(Entity&) = nullptr;
  // A default one. The entity must not have one yet.
  void (*add)(Entity&) = nullptr;
  // Does nothing when the entity has none.
  std::function<void(Entity&)> remove;
  // The entity must have one.
  std::function<nlohmann::json(Entity&)> save;
  // Into the component the entity has, adding a default one first if it has
  // none. Scene is null when no scene is being loaded.
  std::function<void(Entity&, const nlohmann::json&, Scene*)> load;

  // The type's reflected fields. Invalid when it has no WCLASS markers.
  reflect::TypeHandle Reflection() const;
};

// What a registration can say beyond its save and load code.
template <typename T>
struct ComponentOptions {
  bool always_present = false;
  bool in_entity_header = false;
  // Runs before the component is removed, for what its destructor does not
  // release.
  std::function<void(T&)> before_remove;
};

class ComponentRegistry {
 public:
  // `save` is called as save(component, entity) and returns the saved form.
  // `load` is called as load(component, saved, entity, scene) on a component
  // that is already on the entity.
  template <typename T, typename Save, typename Load>
  static void Register(std::string key, Save save, Load load,
                       ComponentOptions<T> options = {});

  // In registration order, which is the order components are saved in.
  // Entries stay where they are once registered, so a pointer to one can be
  // kept.
  static const std::deque<ComponentType>& All();
  static const ComponentType* Find(std::string_view key);
  static const ComponentType* FindByTypeName(std::string_view type_name);
  static const ComponentType* FindById(entt::id_type type_id);

  template <typename T>
  static const ComponentType* Find() {
    return FindById(entt::type_hash<T>::value());
  }

  // Every component of the entity, each under its key.
  static void SerializeAll(Entity& entity, nlohmann::json& out);
  // Every component `in` has a key for.
  static void DeserializeAll(Entity& entity, const nlohmann::json& in,
                             Scene* scene);

  // The saved form of one component, or nothing when the entity has none.
  // Not a null json for that: a component with nothing to save saves as one.
  static std::optional<nlohmann::json> Serialize(Entity& entity,
                                                 const ComponentType& type);
  // Makes the entity's component what `saved` describes: gone for nothing,
  // otherwise built anew from it, the way loading does. Anew, because a saved
  // form leaves out what is at its default, and a component that is in use
  // carries state that loading never has to reset.
  static void Restore(Entity& entity, const ComponentType& type,
                      const std::optional<nlohmann::json>& saved,
                      Scene* scene);

 private:
  static void Install(ComponentType type);
  static std::string ShortName(std::string_view qualified);
};

template <typename T, typename Save, typename Load>
void ComponentRegistry::Register(std::string key, Save save, Load load,
                                 ComponentOptions<T> options) {
  ComponentType type;
  type.key = std::move(key);
  type.type_name = ShortName(entt::type_name<T>::value());
  type.type_id = entt::type_hash<T>::value();
  type.always_present = options.always_present;
  type.in_entity_header = options.in_entity_header;
  type.has = [](Entity& entity) {
    return entity.HasComponent<T>();
  };
  type.add = [](Entity& entity) {
    entity.AddComponent<T>();
  };
  type.remove = [before_remove =
                     std::move(options.before_remove)](Entity& entity) {
    if (!entity.HasComponent<T>()) {
      return;
    }
    if (before_remove) {
      before_remove(entity.GetComponent<T>());
    }
    entity.RemoveComponent<T>();
  };
  type.save = [save = std::move(save)](Entity& entity) -> nlohmann::json {
    return save(entity.GetComponent<T>(), entity);
  };
  type.load = [load = std::move(load)](
                  Entity& entity, const nlohmann::json& saved, Scene* scene) {
    T& component = entity.HasComponent<T>() ? entity.GetComponent<T>()
                                            : entity.AddComponent<T>();
    load(component, saved, entity, scene);
  };
  Install(std::move(type));
}

}  // namespace wiesel
