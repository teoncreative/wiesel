//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "systems/w_behavior_system.h"

#include "systems/w_transform_system.h"

#include <ranges>

#include "behavior/w_behavior.h"
#include "scene/w_scene.h"

namespace wiesel {

void BehaviorSystem::Update(Scene& scene, float delta_time) {
  PROFILE_ZONE_SCOPED_N("BehaviorSystem::Update");
  entt::registry& registry = scene.GetRegistry();
  for (const auto& entity : registry.view<BehaviorsComponent>()) {
    BehaviorsComponent& component = registry.get<BehaviorsComponent>(entity);
    for (const auto& value : component.behaviors_ | std::views::values) {
      value->OnUpdate(delta_time);
    }
  }
}

// Run headless on a real rig: a bone pose read here is this frame's.
// TOCHECK: nothing of it has been drawn. Check an entity a script puts on a
// bone here sits on it without a frame of lag.
void LateBehaviorSystem::Update(Scene& scene, float delta_time) {
  PROFILE_ZONE_SCOPED_N("LateBehaviorSystem::Update");
  entt::registry& registry = scene.GetRegistry();
  bool any_ran = false;
  for (const auto& entity : registry.view<BehaviorsComponent>()) {
    BehaviorsComponent& component = registry.get<BehaviorsComponent>(entity);
    for (const auto& value : component.behaviors_ | std::views::values) {
      any_ran = value->OnLateUpdate(delta_time) || any_ran;
    }
  }
  // Transforms were settled before animation. Settle what the scripts just
  // moved, so it is drawn where they put it.
  if (any_ran) {
    if (auto* transforms = scene.GetSystem<TransformSystem>()) {
      transforms->Update(scene, delta_time);
    }
  }
}

}  // namespace wiesel
