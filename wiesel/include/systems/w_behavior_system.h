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

#include "systems/w_system.h"

namespace wiesel {

class BehaviorSystem : public ISystem {
 public:
  void Update(Scene& scene, float delta_time) override;

  const char* GetName() const override { return "Behavior"; }

  int GetPriority() const override { return 300; }

  bool RunOnFirstUpdate() const override { return false; }
};

// Runs the scripts' OnLateUpdate, after animation has posed the rigs and
// before cameras and rendering read the scene. What a script moves there is
// picked up in the same frame.
class LateBehaviorSystem : public ISystem {
 public:
  void Update(Scene& scene, float delta_time) override;

  const char* GetName() const override { return "LateBehavior"; }

  // After Animation (1050), before Camera (1200).
  int GetPriority() const override { return 1100; }

  bool RunOnFirstUpdate() const override { return false; }
};

}  // namespace wiesel
