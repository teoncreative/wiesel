//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "particles/w_trail.h"

#include <algorithm>

namespace wiesel {

bool AddTrailNode(std::vector<RibbonNode>& nodes, const glm::vec3& position,
                  float along) {
  if (!nodes.empty()) {
    const RibbonNode& previous = nodes.back();
    if (glm::distance(previous.position, position) < 1e-5f) {
      return true;
    }
    if (along > 1.0f) {
      float span = along - previous.u;
      float cut = span > 1e-5f ? (1.0f - previous.u) / span : 0.0f;
      RibbonNode& node = nodes.emplace_back();
      node.position = glm::mix(previous.position, position, cut);
      node.u = 1.0f;
      return false;
    }
  }
  RibbonNode& node = nodes.emplace_back();
  node.position = position;
  node.u = glm::min(along, 1.0f);
  return true;
}

const glm::vec3& TrailSet::Trail::position(uint32_t index) const {
  size_t size = points_.size();
  return points_[(next_ + size - 1 - index) % size].position;
}

float TrailSet::Trail::birth_time(uint32_t index) const {
  size_t size = points_.size();
  return points_[(next_ + size - 1 - index) % size].birth_time;
}

TrailHandle TrailSet::Begin(AssetHandle effect, const TrailSettings& settings,
                            float width, const glm::vec4& tint) {
  uint32_t index;
  if (!free_.empty()) {
    index = free_.back();
    free_.pop_back();
  } else {
    index = static_cast<uint32_t>(trails_.size());
    trails_.emplace_back();
  }
  Trail& trail = trails_[index];
  trail.effect = effect;
  trail.settings = settings;
  // Two points at least, or there is no ribbon to draw.
  trail.settings.max_points = std::max<uint32_t>(settings.max_points, 2);
  trail.settings.lifetime = std::max(settings.lifetime, 0.0001f);
  trail.width = width;
  trail.tint = tint;
  trail.seed = next_seed_++;
  trail.has_head = false;
  // The buffer of a recycled slot is kept, so a trail costs no allocation
  // once the set has warmed up.
  trail.points_.resize(trail.settings.max_points);
  trail.next_ = 0;
  trail.count_ = 0;
  trail.in_use_ = true;
  trail.stopped_ = false;
  live_count_++;
  return {index, trail.generation_};
}

void TrailSet::Append(TrailHandle handle, const glm::vec3& position) {
  Trail* trail = Find(handle);
  if (!trail || trail->stopped_) {
    return;
  }
  trail->head = position;
  trail->has_head = true;
  if (trail->count_ > 0 && glm::distance(trail->position(0), position) <
                               trail->settings.min_distance) {
    return;
  }
  trail->points_[trail->next_] = {position, clock_};
  trail->next_ = (trail->next_ + 1) % trail->settings.max_points;
  trail->count_ = std::min(trail->count_ + 1, trail->settings.max_points);
}

void TrailSet::Stop(TrailHandle handle) {
  Trail* trail = Find(handle);
  if (!trail || trail->stopped_) {
    return;
  }
  // The head becomes the last point, so the ribbon keeps reaching where the
  // trail ended.
  if (trail->has_head && trail->count_ > 0 &&
      glm::distance(trail->position(0), trail->head) > 1e-5f) {
    trail->points_[trail->next_] = {trail->head, clock_};
    trail->next_ = (trail->next_ + 1) % trail->settings.max_points;
    trail->count_ = std::min(trail->count_ + 1, trail->settings.max_points);
  }
  trail->has_head = false;
  trail->stopped_ = true;
  if (trail->count_ == 0) {
    Free(*trail);
  }
}

void TrailSet::Clear(TrailHandle handle) {
  if (Trail* trail = Find(handle)) {
    Free(*trail);
  }
}

void TrailSet::ClearAll() {
  for (Trail& trail : trails_) {
    if (trail.in_use_) {
      Free(trail);
    }
  }
}

bool TrailSet::IsAlive(TrailHandle handle) const {
  return Find(handle) != nullptr;
}

void TrailSet::Update(float delta_time) {
  clock_ += delta_time;
  for (Trail& trail : trails_) {
    if (!trail.in_use_) {
      continue;
    }
    while (trail.count_ > 0 && clock_ - trail.birth_time(trail.count_ - 1) >
                                   trail.settings.lifetime) {
      trail.count_--;
    }
    if (trail.stopped_ && trail.count_ == 0) {
      Free(trail);
    }
  }
}

void TrailSet::BuildNodes(const Trail& trail,
                          std::vector<RibbonNode>& nodes) const {
  nodes.clear();
  if (trail.has_head) {
    AddTrailNode(nodes, trail.head, 0.0f);
  }
  for (uint32_t i = 0; i < trail.count_; i++) {
    float along = (clock_ - trail.birth_time(i)) / trail.settings.lifetime;
    if (!AddTrailNode(nodes, trail.position(i), along)) {
      break;
    }
  }
}

TrailSet::Trail* TrailSet::Find(TrailHandle handle) {
  if (handle.index >= trails_.size()) {
    return nullptr;
  }
  Trail& trail = trails_[handle.index];
  if (!trail.in_use_ || trail.generation_ != handle.generation) {
    return nullptr;
  }
  return &trail;
}

const TrailSet::Trail* TrailSet::Find(TrailHandle handle) const {
  return const_cast<TrailSet*>(this)->Find(handle);
}

void TrailSet::Free(Trail& trail) {
  trail.in_use_ = false;
  trail.count_ = 0;
  trail.has_head = false;
  // Handles to this slot from before no longer match.
  trail.generation_++;
  free_.push_back(static_cast<uint32_t>(&trail - trails_.data()));
  live_count_--;
}

}  // namespace wiesel
