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

#include <array>
#include <cstdint>
#include <glm/glm.hpp>
#include <vector>

namespace wiesel {

// Samples per baked curve or gradient.
inline constexpr int kParticleLutSize = 64;

enum class ParticleCurveInterp : uint8_t {
  Linear = 0,
  Smooth = 1,  // cubic through the keys
  Step = 2,
};

struct ParticleCurveKey {
  float time = 0.0f;  // 0..1
  float value = 0.0f;
};

// Scalar curve over normalized time. Keys only change through Set, which
// rebakes the lookup table Evaluate reads.
class ParticleCurve {
 public:
  ParticleCurve();
  ParticleCurve(float start, float end);
  ParticleCurve(std::vector<ParticleCurveKey> keys, ParticleCurveInterp interp);

  const std::vector<ParticleCurveKey>& keys() const { return keys_; }

  ParticleCurveInterp interp() const { return interp_; }

  // Sorts by time and clamps times to 0..1. An empty list becomes a flat 1.
  void Set(std::vector<ParticleCurveKey> keys, ParticleCurveInterp interp);

  // Baked lookup, linear between samples.
  float Evaluate(float t) const {
    float x = glm::clamp(t, 0.0f, 1.0f) * (kParticleLutSize - 1);
    int i = static_cast<int>(x);
    if (i >= kParticleLutSize - 1) {
      return lut_[kParticleLutSize - 1];
    }
    float f = x - static_cast<float>(i);
    return lut_[i] + (lut_[i + 1] - lut_[i]) * f;
  }

  // Straight from the keys. For drawing and baking, not per particle.
  float EvaluateExact(float t) const;

 private:
  void Bake();

  std::vector<ParticleCurveKey> keys_;
  ParticleCurveInterp interp_ = ParticleCurveInterp::Smooth;
  std::array<float, kParticleLutSize> lut_{};
};

struct ParticleGradientKey {
  float time = 0.0f;  // 0..1
  glm::vec4 color{1.0f};
};

// Color ramp over normalized time, linear between keys. Same bake rule as
// ParticleCurve.
class ParticleGradient {
 public:
  ParticleGradient();
  ParticleGradient(const glm::vec4& start, const glm::vec4& end);
  explicit ParticleGradient(std::vector<ParticleGradientKey> keys);

  const std::vector<ParticleGradientKey>& keys() const { return keys_; }

  // Sorts by time and clamps times to 0..1. An empty list becomes white.
  void Set(std::vector<ParticleGradientKey> keys);

  glm::vec4 Evaluate(float t) const {
    float x = glm::clamp(t, 0.0f, 1.0f) * (kParticleLutSize - 1);
    int i = static_cast<int>(x);
    if (i >= kParticleLutSize - 1) {
      return lut_[kParticleLutSize - 1];
    }
    float f = x - static_cast<float>(i);
    return lut_[i] + (lut_[i + 1] - lut_[i]) * f;
  }

  glm::vec4 EvaluateExact(float t) const;

 private:
  void Bake();

  std::vector<ParticleGradientKey> keys_;
  std::array<glm::vec4, kParticleLutSize> lut_{};
};

enum class ParticleValueMode : uint8_t {
  Constant = 0,
  Range = 1,       // random between constant_min and constant
  Curve = 2,       // curve * multiplier
  CurveRange = 3,  // random between curve_min and curve, * multiplier
};

// A number that can be fixed, random, or driven by a curve. `t` is the
// emitter's normalized time for start values and the particle's normalized
// age for over-lifetime values. `random` is a stable 0..1 pick.
struct ParticleValue {
  ParticleValueMode mode = ParticleValueMode::Constant;
  float constant = 0.0f;
  float constant_min = 0.0f;
  float multiplier = 1.0f;
  ParticleCurve curve;
  ParticleCurve curve_min;

  static ParticleValue Constant(float value);
  static ParticleValue Range(float min, float max);
  static ParticleValue Curve(float start, float end, float multiplier = 1.0f);

  float Evaluate(float t, float random) const {
    switch (mode) {
      case ParticleValueMode::Constant:
        return constant;
      case ParticleValueMode::Range:
        return constant_min + (constant - constant_min) * random;
      case ParticleValueMode::Curve:
        return curve.Evaluate(t) * multiplier;
      case ParticleValueMode::CurveRange: {
        float lo = curve_min.Evaluate(t);
        float hi = curve.Evaluate(t);
        return (lo + (hi - lo) * random) * multiplier;
      }
    }
    return constant;
  }
};

enum class ParticleColorMode : uint8_t {
  Constant = 0,
  Range = 1,  // random between color_min and color
  Gradient = 2,
  GradientRange = 3,  // random between gradient_min and gradient
};

// Color counterpart of ParticleValue.
struct ParticleColor {
  ParticleColorMode mode = ParticleColorMode::Constant;
  glm::vec4 color{1.0f};
  glm::vec4 color_min{1.0f};
  ParticleGradient gradient;
  ParticleGradient gradient_min;

  static ParticleColor Constant(const glm::vec4& value);
  static ParticleColor Gradient(const glm::vec4& start, const glm::vec4& end);

  glm::vec4 Evaluate(float t, float random) const {
    switch (mode) {
      case ParticleColorMode::Constant:
        return color;
      case ParticleColorMode::Range:
        return glm::mix(color_min, color, random);
      case ParticleColorMode::Gradient:
        return gradient.Evaluate(t);
      case ParticleColorMode::GradientRange:
        return glm::mix(gradient_min.Evaluate(t), gradient.Evaluate(t), random);
    }
    return color;
  }
};

}  // namespace wiesel
