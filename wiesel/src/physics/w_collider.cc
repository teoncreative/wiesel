
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//
#include "physics/w_collider.h"

namespace wiesel {

ColliderKind GetColliderKind(const entt::registry& registry,
                             entt::entity entity) {
  if (!registry.valid(entity)) {
    return {};
  }
  if (const auto* box = registry.try_get<BoxColliderComponent>(entity)) {
    return {box->collision_group, box->is_trigger};
  }
  if (const auto* sphere = registry.try_get<SphereColliderComponent>(entity)) {
    return {sphere->collision_group, sphere->is_trigger};
  }
  if (const auto* capsule =
          registry.try_get<CapsuleColliderComponent>(entity)) {
    return {capsule->collision_group, capsule->is_trigger};
  }
  if (const auto* mesh = registry.try_get<MeshColliderComponent>(entity)) {
    return {mesh->collision_group, mesh->is_trigger};
  }
  if (const auto* field =
          registry.try_get<HeightfieldColliderComponent>(entity)) {
    return {field->collision_group, false};
  }
  return {};
}

}  // namespace wiesel
