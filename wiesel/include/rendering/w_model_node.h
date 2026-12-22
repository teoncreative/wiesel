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

#include "asset/w_asset_handle.h"
#include "w_pch.h"

namespace wiesel {

class Scene;
struct Model;

// A named node of a model is a socket to attach things to, and on a skinned
// model a bone. These read where one is.

// Where a node sits as seen from a mesh of its model, which is how it sits on
// an entity drawing that mesh. A mesh index below zero gives the node in the
// model's own space. False when the model has no node of that name.
bool FindModelNodeTransform(const Model& model, const std::string& node_name,
                            int32_t relative_to_mesh, glm::mat4& out);

// The model the entity draws: its own mesh renderer's, or the one its
// animation plays on.
AssetHandle GetEntityModel(Scene& scene, entt::entity entity);

// World transform of a node of the model the entity draws. Follows the pose
// when the model is animated. Both the entity's transform and the pose are
// the ones of the last update.
bool FindEntityNodeTransform(Scene& scene, entt::entity entity,
                             const Model& model, const std::string& node_name,
                             glm::mat4& out);

}  // namespace wiesel
