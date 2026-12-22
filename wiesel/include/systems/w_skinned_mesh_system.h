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

#include "systems/w_system.h"

namespace wiesel {

// Keeps a SkeletalAnimRuntime on every entity skinned meshes name as their
// skeleton root, on the model those meshes draw. Runs before rendering so
// render features never need to create components.
class SkinnedMeshSystem : public ISystem {
 public:
  void Update(Scene& scene, float delta_time) override;

  // Puts each rig on the model of the skinned meshes that name it. A rig
  // keeps the model it is on while any of them still draws it.
  static void BindRigs(entt::registry& registry);

  const char* GetName() const override { return "SkinnedMesh"; }

  int GetPriority() const override { return 1040; }  // before Animation (1050)

  bool RunOnFirstUpdate() const override { return true; }

  bool RunInEditor() const override { return true; }
};

}  // namespace wiesel
