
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

#include "scene/w_lights.h"
#include "w_pch.h"

namespace wiesel {

// Splits what a camera sees into cells, by place on the screen and by depth,
// and lists which point lights reach each of them. A pixel then only looks at
// the lights of its cell, however many there are in the scene. Lights that
// reach a large part of the view are listed once for all cells.
class LightClusters {
 public:
  // The shaders have the same numbers, see lights.glsl.
  static constexpr uint32_t kWide = 16;
  static constexpr uint32_t kHigh = 9;
  static constexpr uint32_t kDeep = 24;
  static constexpr uint32_t kCells = kWide * kHigh * kDeep;
  // Room for the lists of the cells. Lights that do not fit are listed for
  // all cells too, which costs time but loses none.
  static constexpr uint32_t kMaxEntries = 64 * 1024;
  static constexpr uint32_t kMaxWords =
      2 * (kCells + 1) + kMaxEntries + kMaxPointLights;

  void Build(std::span<const LightPoint> lights, const glm::mat4& view,
             const glm::mat4& projection, float near_plane, float far_plane);

  // For every cell where its list starts in here and how long it is, the same
  // for the lights of all cells, then the lists: numbers of lights.
  const std::vector<uint32_t>& words() const { return words_; }

  // Depth to slice: log(depth / start) * scale.
  float start() const { return start_; }
  float scale() const { return scale_; }

  // The lights of the cell at a place of the screen, from (0, 0) at the top
  // left to (1, 1), and a depth.
  std::span<const uint32_t> At(const glm::vec2& place, float depth) const;
  // The lights of all cells.
  std::span<const uint32_t> Everywhere() const { return List(kCells); }

 private:
  // The cells of one slice that a light may reach, both ends included.
  struct Patch {
    uint32_t light;
    uint32_t slice;
    glm::uvec2 low;
    glm::uvec2 high;

    uint32_t cells() const {
      return (high.x - low.x + 1) * (high.y - low.y + 1);
    }
  };

  uint32_t Slice(float depth) const;
  // Adds the patches of a light and returns how many cells they have.
  uint32_t AddPatches(uint32_t index, const LightPoint& light,
                      const glm::mat4& view, const glm::mat4& projection);
  std::span<const uint32_t> List(uint32_t cell) const {
    return std::span(words_).subspan(words_[2 * cell], words_[2 * cell + 1]);
  }

  std::vector<uint32_t> words_;
  std::vector<Patch> patches_;
  std::vector<uint32_t> everywhere_;
  float start_ = 1.0f;
  float scale_ = 0.0f;
  float near_ = 0.0f;
  float far_ = 1.0f;
};

}  // namespace wiesel
