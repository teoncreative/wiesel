//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

//
// The save and load code of the engine's components, and the helpers it
// shares. The registry they are registered with is ComponentRegistry.
//

#pragma once

#include <functional>
#include <glm/glm.hpp>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace wiesel {

// --- Shared serialization helpers ---

namespace SerializeUtil {

nlohmann::json Vec2(const glm::vec2& v);
nlohmann::json Vec3(const glm::vec3& v);
nlohmann::json Vec4(const glm::vec4& v);

glm::vec2 Vec2(const nlohmann::json& v, glm::vec2 fallback = {0, 0});
glm::vec3 Vec3(const nlohmann::json& v, glm::vec3 fallback = {0, 0, 0});
glm::vec4 Vec4(const nlohmann::json& v, glm::vec4 fallback = {0, 0, 0, 0});

}  // namespace SerializeUtil

// Registers the engine's components with ComponentRegistry, each with the
// code that saves and loads it. Call once from Engine::InitEngine().
void InitializeComponentSerializers();

}  // namespace wiesel
