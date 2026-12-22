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

#include <entt/entt.hpp>

#include "rendering/w_mesh_renderer.h"
#include "ui/w_canvas.h"
#include "ui/w_navigable.h"

namespace wiesel {

// The component fields that point at another entity by handle. A handle does
// not survive its entity being destroyed and recreated, so whoever recreates
// entities (the editor's undo) has to find these and point them again. A new
// field of this kind belongs here. Parent and children are not part of it,
// and a constraint names its target by id.
enum class EntityLinkSlot {
  NavUp,
  NavDown,
  NavLeft,
  NavRight,
  SkeletonRoot,
  CanvasCamera,
};

// Calls visit(EntityLinkSlot, entt::entity& link) for each such field on the
// components `entity` has.
template <typename Fn>
void ForEachEntityLink(entt::registry& registry, entt::entity entity,
                       Fn&& visit) {
  if (auto* navigable = registry.try_get<NavigableComponent>(entity)) {
    visit(EntityLinkSlot::NavUp, navigable->nav_up);
    visit(EntityLinkSlot::NavDown, navigable->nav_down);
    visit(EntityLinkSlot::NavLeft, navigable->nav_left);
    visit(EntityLinkSlot::NavRight, navigable->nav_right);
  }
  if (auto* skinned = registry.try_get<SkinnedMeshRendererComponent>(entity)) {
    visit(EntityLinkSlot::SkeletonRoot, skinned->skeleton_root);
  }
  if (auto* canvas = registry.try_get<CanvasComponent>(entity)) {
    visit(EntityLinkSlot::CanvasCamera, canvas->camera_entity);
  }
}

}  // namespace wiesel
