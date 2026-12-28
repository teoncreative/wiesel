
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "rendering/w_draw_order.h"

#include <numeric>

namespace wiesel {

DrawOrder OrderBackToFront(std::span<const DrawKey> keys) {
  DrawOrder order;
  order.draws.resize(keys.size());
  std::iota(order.draws.begin(), order.draws.end(), 0u);
  std::stable_sort(order.draws.begin(), order.draws.end(),
                   [&keys](uint32_t a, uint32_t b) {
                     return keys[a].depth > keys[b].depth;
                   });
  for (uint32_t i = 0; i < order.draws.size(); i++) {
    const DrawKey& key = keys[order.draws[i]];
    if (order.runs.empty() ||
        !key.SharesStateWith(keys[order.draws[order.runs.back().first]])) {
      order.runs.push_back({i, 0});
    }
    order.runs.back().count++;
  }
  return order;
}

}  // namespace wiesel
