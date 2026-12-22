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

#include <glm/glm.hpp>
#include <memory>

#include "asset/w_asset_handle.h"
#include "core/w_reflect.h"

namespace wiesel {

class ParticleEmitter;

// Plays a .wparticle effect at the entity's transform. The effect holds every
// setting; the fields here are per-entity overrides.
WCLASS()
struct ParticleEmitterComponent {
  WPROPERTY(Serializable)
  AssetHandle effect;

  WPROPERTY(Serializable)
  bool play_on_start = true;

  // Multiplies emission rates and burst counts.
  WPROPERTY(Serializable, Animatable)
  float rate_scale = 1.0f;

  // Multiplies every particle's color.
  WPROPERTY(Serializable, Animatable)
  glm::vec4 tint = {1.0f, 1.0f, 1.0f, 1.0f};
};

// Simulation state for one emitter entity. Added and removed by
// ParticleSystem, never serialized.
struct ParticleEmitterRuntime {
  ParticleEmitterRuntime();
  ~ParticleEmitterRuntime();
  ParticleEmitterRuntime(ParticleEmitterRuntime&&) noexcept;
  ParticleEmitterRuntime& operator=(ParticleEmitterRuntime&&) noexcept;

  std::unique_ptr<ParticleEmitter> emitter;
  // play_on_start has been applied.
  bool started = false;
};

}  // namespace wiesel
