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

#include <nlohmann/json_fwd.hpp>

#include "animation/w_animation_controller.h"

namespace wiesel {

nlohmann::json SaveAnimationController(const AnimationController& controller);
// Null for a file of another version.
std::shared_ptr<AnimationController> LoadAnimationController(
    const nlohmann::json& saved);
// Every clip a controller plays, some more than once.
std::vector<AssetHandle> ClipsOf(const AnimationController& controller);

}  // namespace wiesel
