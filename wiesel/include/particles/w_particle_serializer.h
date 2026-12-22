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

#include "particles/w_particle_effect.h"

namespace wiesel {

// The .wparticle file format. Missing keys keep their defaults, so older
// files load after new settings are added.
nlohmann::json SerializeParticleEffect(const ParticleEffectData& effect);
void DeserializeParticleEffect(const nlohmann::json& j,
                               ParticleEffectData& effect);

// Curves and gradients on their own, for other owners of these types. The
// readers leave `out` alone when `key` is missing.
nlohmann::json SerializeParticleCurve(const ParticleCurve& curve);
void DeserializeParticleCurve(const nlohmann::json& j, const char* key,
                              ParticleCurve& out);
nlohmann::json SerializeParticleGradient(const ParticleGradient& gradient);
void DeserializeParticleGradient(const nlohmann::json& j, const char* key,
                                 ParticleGradient& out);

}  // namespace wiesel
