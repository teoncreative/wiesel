//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "particles/w_particle_curve.h"

#include <algorithm>

namespace wiesel {

namespace {

// Tangent at key i from its neighbors, one-sided at the ends.
float KeyTangent(const std::vector<ParticleCurveKey>& keys, size_t i) {
  size_t prev = i == 0 ? 0 : i - 1;
  size_t next = i + 1 >= keys.size() ? i : i + 1;
  float dt = keys[next].time - keys[prev].time;
  if (dt <= 1e-6f) {
    return 0.0f;
  }
  return (keys[next].value - keys[prev].value) / dt;
}

}  // namespace

ParticleCurve::ParticleCurve() : ParticleCurve(1.0f, 1.0f) {}

ParticleCurve::ParticleCurve(float start, float end) {
  Set({{0.0f, start}, {1.0f, end}}, ParticleCurveInterp::Smooth);
}

ParticleCurve::ParticleCurve(std::vector<ParticleCurveKey> keys,
                             ParticleCurveInterp interp) {
  Set(std::move(keys), interp);
}

void ParticleCurve::Set(std::vector<ParticleCurveKey> keys,
                        ParticleCurveInterp interp) {
  if (keys.empty()) {
    keys.push_back({0.0f, 1.0f});
  }
  for (ParticleCurveKey& key : keys) {
    key.time = glm::clamp(key.time, 0.0f, 1.0f);
  }
  std::stable_sort(keys.begin(), keys.end(),
                   [](const ParticleCurveKey& a, const ParticleCurveKey& b) {
                     return a.time < b.time;
                   });
  keys_ = std::move(keys);
  interp_ = interp;
  Bake();
}

float ParticleCurve::EvaluateExact(float t) const {
  if (keys_.empty()) {
    return 1.0f;
  }
  if (t <= keys_.front().time) {
    return keys_.front().value;
  }
  if (t >= keys_.back().time) {
    return keys_.back().value;
  }
  size_t hi = 1;
  while (hi < keys_.size() - 1 && keys_[hi].time < t) {
    hi++;
  }
  size_t lo = hi - 1;
  const ParticleCurveKey& a = keys_[lo];
  const ParticleCurveKey& b = keys_[hi];
  float span = b.time - a.time;
  if (span <= 1e-6f) {
    return b.value;
  }
  float u = (t - a.time) / span;
  switch (interp_) {
    case ParticleCurveInterp::Step:
      return a.value;
    case ParticleCurveInterp::Linear:
      return a.value + (b.value - a.value) * u;
    case ParticleCurveInterp::Smooth: {
      float m0 = KeyTangent(keys_, lo) * span;
      float m1 = KeyTangent(keys_, hi) * span;
      float u2 = u * u;
      float u3 = u2 * u;
      return (2.0f * u3 - 3.0f * u2 + 1.0f) * a.value +
             (u3 - 2.0f * u2 + u) * m0 + (-2.0f * u3 + 3.0f * u2) * b.value +
             (u3 - u2) * m1;
    }
  }
  return a.value;
}

void ParticleCurve::Bake() {
  for (int i = 0; i < kParticleLutSize; i++) {
    float t = static_cast<float>(i) / (kParticleLutSize - 1);
    lut_[i] = EvaluateExact(t);
  }
}

ParticleGradient::ParticleGradient()
    : ParticleGradient(glm::vec4(1.0f), glm::vec4(1.0f)) {}

ParticleGradient::ParticleGradient(const glm::vec4& start,
                                   const glm::vec4& end) {
  Set({{0.0f, start}, {1.0f, end}});
}

ParticleGradient::ParticleGradient(std::vector<ParticleGradientKey> keys) {
  Set(std::move(keys));
}

void ParticleGradient::Set(std::vector<ParticleGradientKey> keys) {
  if (keys.empty()) {
    keys.push_back({0.0f, glm::vec4(1.0f)});
  }
  for (ParticleGradientKey& key : keys) {
    key.time = glm::clamp(key.time, 0.0f, 1.0f);
  }
  std::stable_sort(
      keys.begin(), keys.end(),
      [](const ParticleGradientKey& a, const ParticleGradientKey& b) {
        return a.time < b.time;
      });
  keys_ = std::move(keys);
  Bake();
}

glm::vec4 ParticleGradient::EvaluateExact(float t) const {
  if (keys_.empty()) {
    return glm::vec4(1.0f);
  }
  if (t <= keys_.front().time) {
    return keys_.front().color;
  }
  if (t >= keys_.back().time) {
    return keys_.back().color;
  }
  size_t hi = 1;
  while (hi < keys_.size() - 1 && keys_[hi].time < t) {
    hi++;
  }
  const ParticleGradientKey& a = keys_[hi - 1];
  const ParticleGradientKey& b = keys_[hi];
  float span = b.time - a.time;
  if (span <= 1e-6f) {
    return b.color;
  }
  return glm::mix(a.color, b.color, (t - a.time) / span);
}

void ParticleGradient::Bake() {
  for (int i = 0; i < kParticleLutSize; i++) {
    float t = static_cast<float>(i) / (kParticleLutSize - 1);
    lut_[i] = EvaluateExact(t);
  }
}

ParticleValue ParticleValue::Constant(float value) {
  ParticleValue v;
  v.mode = ParticleValueMode::Constant;
  v.constant = value;
  v.constant_min = value;
  return v;
}

ParticleValue ParticleValue::Range(float min, float max) {
  ParticleValue v;
  v.mode = ParticleValueMode::Range;
  v.constant = max;
  v.constant_min = min;
  return v;
}

ParticleValue ParticleValue::Curve(float start, float end, float multiplier) {
  ParticleValue v;
  v.mode = ParticleValueMode::Curve;
  v.constant = multiplier;
  v.constant_min = multiplier;
  v.multiplier = multiplier;
  v.curve = ParticleCurve(start, end);
  v.curve_min = ParticleCurve(start, end);
  return v;
}

ParticleColor ParticleColor::Constant(const glm::vec4& value) {
  ParticleColor c;
  c.mode = ParticleColorMode::Constant;
  c.color = value;
  c.color_min = value;
  return c;
}

ParticleColor ParticleColor::Gradient(const glm::vec4& start,
                                      const glm::vec4& end) {
  ParticleColor c;
  c.mode = ParticleColorMode::Gradient;
  c.gradient = ParticleGradient(start, end);
  c.gradient_min = ParticleGradient(start, end);
  return c;
}

}  // namespace wiesel
