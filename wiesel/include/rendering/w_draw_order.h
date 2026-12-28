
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

#include "w_pch.h"

namespace wiesel {

// What a mesh pass needs to know of a draw to put it in order.
struct DrawKey {
  float depth = 0.0f;  // along the view, of the middle of the mesh
  const void* pipeline = nullptr;
  const void* mesh = nullptr;
  const void* material = nullptr;
  uint32_t lod = 0;

  bool SharesStateWith(const DrawKey& other) const {
    return pipeline == other.pipeline && mesh == other.mesh &&
           material == other.material && lod == other.lod;
  }
};

// Draws `first` to `first + count - 1` of an order share everything, so one
// instanced draw can do them.
struct DrawRun {
  uint32_t first = 0;
  uint32_t count = 0;

  bool operator==(const DrawRun&) const = default;
};

struct DrawOrder {
  std::vector<uint32_t> draws;  // indices of the keys
  std::vector<DrawRun> runs;
};

// Far to near, which is how blended surfaces have to be drawn. What is equally
// far keeps its order.
DrawOrder OrderBackToFront(std::span<const DrawKey> keys);

}  // namespace wiesel
