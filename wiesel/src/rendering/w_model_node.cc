//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "rendering/w_model_node.h"

#include "rendering/w_mesh.h"
#include "rendering/w_mesh_renderer.h"
#include "scene/w_components.h"
#include "scene/w_scene.h"

namespace wiesel {

namespace {

// The hierarchy node a mesh of the model hangs on, or -1.
int32_t MeshNode(const Model& model, int32_t mesh_index) {
  if (mesh_index < 0 ||
      mesh_index >= static_cast<int32_t>(model.meshes.size())) {
    return -1;
  }
  return model.meshes[mesh_index]->node_index;
}

}  // namespace

bool FindModelNodeTransform(const Model& model, const std::string& node_name,
                            int32_t relative_to_mesh, glm::mat4& out) {
  const NodeHierarchy& hierarchy = model.node_hierarchy;
  int32_t node = hierarchy.FindNode(node_name);
  if (node < 0) {
    return false;
  }
  int32_t mesh_node = MeshNode(model, relative_to_mesh);
  if (mesh_node < 0) {
    // The space static meshes of the model are placed in.
    out = hierarchy.GetWorldTransformExcludingRoot(node);
    return true;
  }
  out = glm::inverse(hierarchy.GetWorldTransform(mesh_node)) *
        hierarchy.GetWorldTransform(node);
  return true;
}

AssetHandle GetEntityModel(Scene& scene, entt::entity entity) {
  entt::registry& registry = scene.GetRegistry();
  if (!registry.valid(entity)) {
    return {};
  }
  if (auto* mesh = registry.try_get<MeshRendererComponent>(entity)) {
    return mesh->model_handle;
  }
  if (auto* skinned = registry.try_get<SkinnedMeshRendererComponent>(entity)) {
    return skinned->model_handle;
  }
  if (auto* skeleton = registry.try_get<SkeletalAnimRuntime>(entity)) {
    return skeleton->model_handle;
  }
  return {};
}

bool FindEntityNodeTransform(Scene& scene, entt::entity entity,
                             const Model& model, const std::string& node_name,
                             glm::mat4& out) {
  entt::registry& registry = scene.GetRegistry();
  if (!registry.valid(entity)) {
    return false;
  }

  // A skinned mesh is posed by the entity its skeleton plays on, and only
  // by that: without a pose yet there is nothing to report.
  entt::entity owner = entity;
  int32_t mesh_index = -1;
  auto* skinned = registry.try_get<SkinnedMeshRendererComponent>(entity);
  if (skinned) {
    if (registry.valid(skinned->skeleton_root)) {
      owner = skinned->skeleton_root;
    }
  } else if (auto* mesh = registry.try_get<MeshRendererComponent>(entity)) {
    mesh_index = mesh->mesh_index;
  }

  auto* skeleton = registry.try_get<SkeletalAnimRuntime>(owner);
  if (skeleton || skinned) {
    int32_t node = model.node_hierarchy.FindNode(node_name);
    auto* transform = registry.try_get<TransformComponent>(owner);
    if (!skeleton || !transform || node < 0 ||
        node >= static_cast<int32_t>(skeleton->node_transforms.size())) {
      return false;
    }
    out = transform->GetTransformMatrix() * skeleton->node_transforms[node];
    return true;
  }

  auto* transform = registry.try_get<TransformComponent>(entity);
  glm::mat4 local;
  if (!transform ||
      !FindModelNodeTransform(model, node_name, mesh_index, local)) {
    return false;
  }
  out = transform->GetTransformMatrix() * local;
  return true;
}

}  // namespace wiesel
