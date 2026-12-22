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

namespace wiesel {

// Work an emitter threw away because a limit was hit. Tuning aid: a steady
// count means the effect's budget is too small for how it is used.
struct ParticleDropStats {
  // Particles refused or trimmed by ParticleMainModule::max_particles.
  uint64_t particles = 0;
  // PlayOnceAt calls refused because too many sequences were still running.
  uint64_t sequences = 0;
  // Sub-emitter events refused because one step produced too many.
  uint64_t events = 0;

  ParticleDropStats& operator+=(const ParticleDropStats& other) {
    particles += other.particles;
    sequences += other.sequences;
    events += other.events;
    return *this;
  }
};

}  // namespace wiesel
