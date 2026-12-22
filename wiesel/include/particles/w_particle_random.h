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

#include <cstdint>
#include <glm/glm.hpp>

namespace wiesel {

// Small, fast, seedable generator. One per emitter, so a fixed seed replays
// the same effect.
class ParticleRandom {
 public:
  explicit ParticleRandom(uint32_t seed = 1) { Seed(seed); }

  void Seed(uint32_t seed) { state_ = seed != 0 ? seed : 0x9E3779B9u; }

  uint32_t NextU32() {
    state_ ^= state_ << 13;
    state_ ^= state_ >> 17;
    state_ ^= state_ << 5;
    return state_;
  }

  // 0 <= x < 1
  float Next01() {
    return static_cast<float>(NextU32() >> 8) * (1.0f / 16777216.0f);
  }

  float Range(float min, float max) { return min + (max - min) * Next01(); }

  // Uniform on the unit sphere.
  glm::vec3 UnitVector() {
    float y = Range(-1.0f, 1.0f);
    float phi = Range(0.0f, 6.28318530718f);
    float r = glm::sqrt(glm::max(0.0f, 1.0f - y * y));
    return {r * glm::cos(phi), y, r * glm::sin(phi)};
  }

 private:
  uint32_t state_ = 1;
};

// Stable 0..1 value for one particle and one purpose. Lets every randomized
// property keep its pick for the particle's whole life without storing it.
inline float ParticleHash01(uint32_t seed, uint32_t salt) {
  uint32_t h = seed ^ (salt * 0x9E3779B9u);
  h ^= h >> 16;
  h *= 0x7FEB352Du;
  h ^= h >> 15;
  h *= 0x846CA68Bu;
  h ^= h >> 16;
  return static_cast<float>(h >> 8) * (1.0f / 16777216.0f);
}

}  // namespace wiesel
