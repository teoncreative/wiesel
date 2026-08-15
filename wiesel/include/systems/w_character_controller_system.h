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

// Turns character input into forces on the underlying rigid body. Runs after
// behaviors, so a script's input for this frame is picked up, and before the
// physics step, so the velocities it sets are what actually gets simulated.
class CharacterControllerSystem : public ISystem {
 public:
  void Update(Scene& scene, float delta_time) override;

  const char* GetName() const override { return "CharacterController"; }

  int GetPriority() const override { return 740; }

  bool RunOnFirstUpdate() const override { return false; }
};

}  // namespace wiesel
