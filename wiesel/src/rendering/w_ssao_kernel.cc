
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "rendering/w_ssao_kernel.h"

#include <random>

#include <glm/gtc/constants.hpp>

namespace wiesel {

namespace {

// 0, 1/2, 1/4, 3/4, 1/8 ...: always far from the ones before.
float Spread(uint32_t index) {
  float value = 0.0f;
  float part = 0.5f;
  for (; index > 0; index >>= 1) {
    value += static_cast<float>(index & 1) * part;
    part *= 0.5f;
  }
  return value;
}

}  // namespace

std::array<glm::vec4, WIESEL_SSAO_KERNEL_SIZE> SsaoDirections() {
  constexpr uint32_t kHalf = WIESEL_SSAO_KERNEL_SIZE / 2;
  const float golden = glm::pi<float>() * (3.0f - std::sqrt(5.0f));
  std::array<glm::vec4, WIESEL_SSAO_KERNEL_SIZE> directions;
  for (uint32_t i = 0; i < directions.size(); i++) {
    const uint32_t n = i / 2;
    // Turned by half a step, the far samples fill the gaps of the near ones.
    const float step = static_cast<float>(n) + 0.5f * static_cast<float>(i & 1);
    const float up = Spread(n) + 0.5f / kHalf;
    const float out = std::sqrt(1.0f - up * up);
    directions[i] = {std::cos(golden * step) * out,
                     std::sin(golden * step) * out, up, 0.0f};
  }
  return directions;
}

std::array<glm::vec4, WIESEL_SSAO_NOISE_DIM * WIESEL_SSAO_NOISE_DIM>
SsaoTurns() {
  std::array<glm::vec4, WIESEL_SSAO_NOISE_DIM * WIESEL_SSAO_NOISE_DIM> turns;
  for (size_t i = 0; i < turns.size(); i++) {
    const float angle = glm::two_pi<float>() * static_cast<float>(i) /
                        static_cast<float>(turns.size());
    turns[i] = {std::cos(angle), std::sin(angle), 0.0f, 0.0f};
  }
  // The same every time, or two runs would not draw the same picture.
  std::mt19937 random(1);
  std::shuffle(turns.begin(), turns.end(), random);
  return turns;
}

}  // namespace wiesel
