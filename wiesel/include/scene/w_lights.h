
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

#include <span>

#include "core/w_reflect.h"
#include "particles/w_particle_emitter.h"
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
  // How far it shines in units of the world, fading out softly toward there.
  // 0 = until it is too faint to see. Many small lights that say how far they
  // shine cost little, since a pixel only looks at those that reach it.
  float range = 0.0f;
  // Whether it casts shadows, ray traced ones or else short ones where things
  // touch. Many small lights look right without and cost a lot less.
  uint32_t cast_shadows = 1;
};

static_assert(offsetof(LightPoint, constant) == 48);
static_assert(offsetof(LightPoint, cast_shadows) == 64);
static_assert(sizeof(LightPoint) == 80);

// How far a light shines: its range, or where it gets too faint to see.
float ShineRange(const LightPoint& light);

static const int MAX_LIGHTS = 16;  // directional ones
static constexpr uint32_t kMaxPointLights = 1024;

struct alignas(16) LightsUniformData {
  LightsUniformData() : direct_light_count(0), point_light_count(0) {};

  uint32_t direct_light_count;
  uint32_t point_light_count;
  // What the shaders find the cell of a pixel with, see LightClusters.
  float cluster_start = 1.0f;
  float cluster_scale = 0.0f;
  LightDirect direct_lights[MAX_LIGHTS];
};

static_assert(offsetof(LightsUniformData, direct_lights) == 16);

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
// A frame draws MAX_LIGHTS directional and kMaxPointLights point lights. Past
// that, directional lights are dropped from the end and point lights farthest
// from the focus first.
class LightGatherer {
 public:
  // Every light in the scene, at its world transform, oldest first.
  void Add(Scene& scene);
  // The particles of the scene that shine.
  void AddParticlesOf(Scene& scene);
  // Only the directional ones.
  void AddDirectOf(Scene& scene);
  void AddDirect(const LightDirect& light, const glm::vec3& position,
                 const glm::vec3& direction);
  void AddPoint(const LightPoint& light, const glm::vec3& position);

  // Writes what was added since the last call. Of the point lights over the
  // limit, those nearest to any of the `views` stay. Without one they are
  // dropped in the order they were added too.
  // The point lights come out with the range they shine, those that cast
  // shadows first.
  LightsSkipped Write(LightsUniformData& lights,
                      std::vector<LightPoint>& points,
                      std::span<const glm::vec3> views = {});

 private:
  // The point lights nearest to one of the views first.
  void SortByDistance(std::span<const glm::vec3> views);

  std::vector<LightDirect> direct_;
  std::vector<LightPoint> point_;
  std::vector<ParticleLight> particles_;
  // Only to not allocate them every frame.
  std::vector<std::pair<uint32_t, uint32_t>> ranks_;
  std::vector<LightPoint> sorted_;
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