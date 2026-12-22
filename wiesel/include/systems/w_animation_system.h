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

struct SkeletalAnimRuntime;

class AnimationSystem : public ISystem {
 public:
  void Update(Scene& scene, float delta_time) override;

  const char* GetName() const override { return "Animation"; }

  int GetPriority() const override { return 1050; }

  bool RunOnFirstUpdate() const override { return true; }

  // The skeletal state of an animator entity, made on first use from the
  // skinned meshes that name it as their skeleton root. Null when there are
  // none.
  static SkeletalAnimRuntime* EnsureSkeletalRuntime(entt::registry& registry,
                                                    entt::entity entity);
};

}  // namespace wiesel