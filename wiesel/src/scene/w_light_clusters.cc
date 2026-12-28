
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "scene/w_light_clusters.h"

namespace wiesel {

namespace {

// Slices get longer with the distance. Everything nearer than this is in the
// first one.
constexpr float kFirstDepth = 0.5f;
// TAA moves the picture by parts of a pixel.
constexpr float kMargin = 0.01f;
// A light in more cells than this is listed for all of them.
constexpr uint32_t kManyCells = LightClusters::kCells / 8;

uint32_t Tile(float place, uint32_t count) {
  return static_cast<uint32_t>(glm::clamp(place * static_cast<float>(count),
                                          0.0f,
                                          static_cast<float>(count - 1)));
}

}  // namespace

uint32_t LightClusters::Slice(float depth) const {
  float slice = depth > start_ ? std::log(depth / start_) * scale_ : 0.0f;
  return static_cast<uint32_t>(
      glm::clamp(slice, 0.0f, static_cast<float>(kDeep - 1)));
}

uint32_t LightClusters::AddPatches(uint32_t index, const LightPoint& light,
                                   const glm::mat4& view,
                                   const glm::mat4& projection) {
  const glm::vec3 at(view * glm::vec4(light.base.position, 1.0f));
  const float range = light.range;
  if (range <= 0.0f || at.z + range < near_ || at.z - range > far_) {
    return 0;
  }
  uint32_t cells = 0;
  const uint32_t last = Slice(at.z + range);
  for (uint32_t slice = Slice(at.z - range); slice <= last; slice++) {
    const float from =
        slice == 0 ? near_
                   : start_ * std::exp(static_cast<float>(slice) / scale_);
    const float to =
        slice == kDeep - 1
            ? far_
            : start_ * std::exp(static_cast<float>(slice + 1) / scale_);
    // How wide the light is where it is widest in this slice.
    const float off = glm::clamp(at.z, from, to) - at.z;
    const float left = range * range - off * off;
    if (left <= 0.0f) {
      continue;
    }
    const float wide = std::sqrt(left);
    glm::vec2 low(1.0f);
    glm::vec2 high(0.0f);
    for (float z : {from, to}) {
      for (float side : {-wide, wide}) {
        const glm::vec4 clip =
            projection * glm::vec4(at.x + side, at.y + side, z, 1.0f);
        if (clip.w <= 1e-4f) {
          low = glm::vec2(0.0f);
          high = glm::vec2(1.0f);
          continue;
        }
        const glm::vec2 place = glm::vec2(clip) / clip.w * 0.5f + 0.5f;
        low = glm::min(low, place);
        high = glm::max(high, place);
      }
    }
    low -= kMargin;
    high += kMargin;
    if (high.x < 0.0f || high.y < 0.0f || low.x > 1.0f || low.y > 1.0f) {
      continue;
    }
    const Patch& patch = patches_.emplace_back(
        Patch{index,
              slice,
              {Tile(low.x, kWide), Tile(low.y, kHigh)},
              {Tile(high.x, kWide), Tile(high.y, kHigh)}});
    cells += patch.cells();
  }
  return cells;
}

void LightClusters::Build(std::span<const LightPoint> lights,
                          const glm::mat4& view, const glm::mat4& projection,
                          float near_plane, float far_plane) {
  PROFILE_ZONE_SCOPED_N("LightClusters::Build");
  near_ = near_plane;
  start_ = std::max(near_plane, kFirstDepth);
  far_ = std::max(far_plane, start_ * 1.01f);
  scale_ = static_cast<float>(kDeep) / std::log(far_ / start_);

  patches_.clear();
  everywhere_.clear();
  uint32_t entries = 0;
  for (uint32_t i = 0; i < lights.size(); i++) {
    const size_t before = patches_.size();
    const uint32_t cells = AddPatches(i, lights[i], view, projection);
    if (cells > kManyCells || entries + cells > kMaxEntries) {
      patches_.resize(before);
      everywhere_.push_back(i);
    } else {
      entries += cells;
    }
  }

  auto visit_cells = [this](auto&& visit) {
    for (const Patch& patch : patches_) {
      for (uint32_t y = patch.low.y; y <= patch.high.y; y++) {
        const uint32_t row = (patch.slice * kHigh + y) * kWide;
        for (uint32_t x = patch.low.x; x <= patch.high.x; x++) {
          visit(row + x, patch.light);
        }
      }
    }
  };
  // Lengths first, so that every list gets its place, then the lists.
  words_.assign(2 * (kCells + 1) + entries, 0);
  visit_cells([this](uint32_t cell, uint32_t) { words_[2 * cell + 1]++; });
  uint32_t next = 2 * (kCells + 1);
  for (uint32_t cell = 0; cell < kCells; cell++) {
    words_[2 * cell] = next;
    next += words_[2 * cell + 1];
    words_[2 * cell + 1] = 0;
  }
  visit_cells([this](uint32_t cell, uint32_t light) {
    words_[words_[2 * cell] + words_[2 * cell + 1]++] = light;
  });
  words_[2 * kCells] = next;
  words_[2 * kCells + 1] = static_cast<uint32_t>(everywhere_.size());
  words_.insert(words_.end(), everywhere_.begin(), everywhere_.end());
}

std::span<const uint32_t> LightClusters::At(const glm::vec2& place,
                                            float depth) const {
  return List((Slice(depth) * kHigh + Tile(place.y, kHigh)) * kWide +
              Tile(place.x, kWide));
}

}  // namespace wiesel
