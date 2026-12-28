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

#include "scene/w_lights.h"
#include "systems/w_system.h"

namespace wiesel {

class LightSystem : public ISystem {
 public:
  void Update(Scene& scene, float delta_time) override;

  WIESEL_NODISCARD const char* GetName() const override { return "Light"; }

  WIESEL_NODISCARD int GetPriority() const override { return 900; }

  WIESEL_NODISCARD bool RunOnFirstUpdate() const override { return true; }

  WIESEL_NODISCARD bool RunInEditor() const override { return true; }

  // Writes the renderer's light buffer, which does not exist without a
  // renderer.
  WIESEL_NODISCARD bool RunHeadless() const override { return false; }

 private:
  LightGatherer gatherer_;
  std::vector<LightPoint> points_;  // nobody reads these
};

}  // namespace wiesel
