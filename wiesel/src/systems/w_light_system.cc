//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "systems/w_light_system.h"

#include "rendering/w_renderer.h"
#include "scene/w_lights.h"
#include "scene/w_scene.h"
#include "w_engine.h"

namespace wiesel {

void LightSystem::Update(Scene& scene, float delta_time) {
  PROFILE_ZONE_SCOPED_N("LightSystem::Update");
  // The camera system reads the sun from this list for its cascades. The
  // list a frame draws with is gathered again across all scenes when it
  // renders.
  gatherer_.AddDirectOf(scene);
  gatherer_.Write(Engine::renderer()->lights_data(), points_);
}

}  // namespace wiesel
