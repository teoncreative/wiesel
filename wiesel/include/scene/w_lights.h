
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

#include "core/w_reflect.h"
#include "scene/w_entity.h"
#include "util/w_color.h"
#include "w_pch.h"

namespace wiesel {

struct alignas(16) LightBase {
  LightBase()
      : color({1.0f, 1.0f, 1.0f}),
        ambient(0.20f),
        diffuse(1.0f),
        specular(0.85f),
        density(1.0f) {}

  LightBase(glm::vec3 color, float density, float ambient)
      : color(color), density(density), ambient(ambient) {}

  ~LightBase() = default;

  alignas(16) glm::vec3 position;
  alignas(16) glm::vec3 color;
  float ambient;
  float diffuse;
  float specular;
  float density;
};

struct alignas(16) LightDirect {
  LightDirect() : base({}) {}

  LightDirect(LightBase base) : base(base) {}

  ~LightDirect() = default;

  alignas(16) glm::vec3 direction;
  // Scales the blur of this light's cascaded shadow edges. 1 is the default
  // filter, 0 a hard edge.
  float shadow_softness = 1.0f;
  // Whether the light casts shadows at all. Off makes it a fill light.
  uint32_t cast_shadows = 1;
  LightBase base;
};

// The shaders declare the same struct by hand.
static_assert(offsetof(LightDirect, shadow_softness) == 16);
static_assert(offsetof(LightDirect, cast_shadows) == 20);
static_assert(offsetof(LightDirect, base) == 32);
static_assert(sizeof(LightDirect) == 80);

struct alignas(16) LightPoint {
  LightPoint() : base({}), constant(1.0f), linear(0.09f), exp(0.032f) {}

  LightPoint(LightBase base, float constant, float linear, float exp)
      : base(base), constant(constant), linear(linear), exp(exp) {}

  ~LightPoint() = default;

  LightBase base;
  float constant;
  float linear;
  float exp;
};

static const int MAX_LIGHTS = 16;

struct alignas(16) LightsUniformData {
  LightsUniformData() : direct_light_count(0), point_light_count(0) {};

  uint32_t direct_light_count;
  uint32_t point_light_count;
  LightDirect direct_lights[MAX_LIGHTS];
  LightPoint point_lights[MAX_LIGHTS];
};

// Whether the list has a sun: a first directional light that casts shadows.
inline bool HasSun(const LightsUniformData& lights) {
  return lights.direct_light_count > 0 &&
         lights.direct_lights[0].cast_shadows != 0;
}

// How many lights of each kind did not fit in a frame's list.
struct LightsSkipped {
  uint32_t direct = 0;
  uint32_t point = 0;

  bool operator==(const LightsSkipped&) const = default;
};

// Collects lights and writes the list a frame draws with. Directional lights
// that cast shadows come first, each group in the order it was added. The
// first of them is the sun: cascaded shadows have room for one caster, so
// only a light that casts shadows and leads the list gets them.
//
// A list holds MAX_LIGHTS of each kind. Past that, directional lights are
// dropped from the end and point lights farthest from the focus first.
class LightGatherer {
 public:
  // Every light in the scene, at its world transform, oldest first.
  void Add(Scene& scene);
  void AddDirect(const LightDirect& light, const glm::vec3& position,
                 const glm::vec3& direction);
  void AddPoint(const LightPoint& light, const glm::vec3& position);

  // Writes what was added since the last call. Without a focus, point lights
  // over the limit are dropped in the order they were added too.
  LightsSkipped Write(LightsUniformData& lights,
                      const glm::vec3* focus = nullptr);

 private:
  std::vector<LightDirect> direct_;
  std::vector<LightPoint> point_;
};

WCLASS()

struct LightDirectComponent {
  LightDirectComponent() = default;
  LightDirectComponent(const LightDirectComponent&) = default;

  WPROPERTY(Serializable)
  LightDirect light_data;
};

WCLASS()

struct LightPointComponent {
  LightPointComponent() = default;
  LightPointComponent(const LightPointComponent&) = default;

  WPROPERTY(Serializable)
  LightPoint light_data;
};

}  // namespace wiesel