//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "systems/w_skinned_mesh_system.h"

#include "rendering/w_mesh_renderer.h"
#include "scene/w_scene.h"

namespace wiesel {

namespace {

// Whether a skinned mesh naming `rig` draws `model`.
bool RigDraws(entt::registry& registry, entt::entity rig, AssetHandle model) {
  if (!model.IsValid()) {
    return false;
  }
  for (auto [entity, mr] :
       registry.view<SkinnedMeshRendererComponent>().each()) {
    if (mr.skeleton_root == rig && mr.model_handle == model) {
      return true;
    }
  }
  return false;
}

}  // namespace

void SkinnedMeshSystem::BindRigs(entt::registry& registry) {
  for (auto [entity, mr] :
       registry.view<SkinnedMeshRendererComponent>().each()) {
    if (!registry.valid(mr.skeleton_root) || !mr.model_handle.IsValid()) {
      continue;
    }
    auto& skel = registry.get_or_emplace<SkeletalAnimRuntime>(mr.skeleton_root);
    if (skel.model_handle != mr.model_handle &&
        !RigDraws(registry, mr.skeleton_root, skel.model_handle)) {
      skel.SetModel(mr.model_handle);
    }
  }
}

void SkinnedMeshSystem::Update(Scene& scene, float /*delta_time*/) {
  PROFILE_ZONE_SCOPED_N("SkinnedMeshSystem::Update");
  entt::registry& registry = scene.GetRegistry();
  BindRigs(registry);

  for (auto [entity, skel] : registry.view<SkeletalAnimRuntime>().each()) {
    skel.SyncModel();
  }
}

}  // namespace wiesel
