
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

#include <cmath>
#include <cstdint>

#include <glm/glm.hpp>

namespace wiesel {
template <typename V>
struct Color {
  V red, green, blue, alpha;
};

using Colorf = Color<float>;
using Colori = Color<uint8_t>;

// Colors in files, scripts and the editor are sRGB, what a color picker shows.
// The scene is drawn in linear light. color_space.glsl is the same for shaders.
inline float SrgbToLinear(float c) {
  return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
}
inline float LinearToSrgb(float c) {
  return c <= 0.0031308f ? c * 12.92f
                         : 1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f;
}
inline glm::vec3 SrgbToLinear(const glm::vec3& c) {
  return {SrgbToLinear(c.r), SrgbToLinear(c.g), SrgbToLinear(c.b)};
}
inline glm::vec3 LinearToSrgb(const glm::vec3& c) {
  return {LinearToSrgb(c.r), LinearToSrgb(c.g), LinearToSrgb(c.b)};
}
inline Colorf SrgbToLinear(const Colorf& c) {
  return {SrgbToLinear(c.red), SrgbToLinear(c.green), SrgbToLinear(c.blue),
          c.alpha};
}

}  // namespace wiesel