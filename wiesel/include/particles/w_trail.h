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
#include <vector>

#include "asset/w_asset_handle.h"
#include "particles/w_ribbon.h"

namespace wiesel {

// Names one trail of a TrailSet. A handle whose trail is gone, or whose slot
// has since been given to another trail, is ignored everywhere.
struct TrailHandle {
  uint32_t index = UINT32_MAX;
  uint32_t generation = 0;

  bool operator==(const TrailHandle&) const = default;
};

struct TrailSettings {
  float lifetime = 0.5f;      // seconds a point lasts
  float min_distance = 0.1f;  // between stored points
  uint32_t max_points = 24;
};

// Adds the next node of a trail ribbon, head first. `along` is the node's
// age over the trail's lifetime. A node past 1 has outlived the trail: the
// ribbon ends partway to it and false is returned.
bool AddTrailNode(std::vector<RibbonNode>& nodes, const glm::vec3& position,
                  float along);

// Trails through points a caller feeds in over time, each of which fades by
// its age. Made for things that move without an entity of their own, or
// whose entity is pooled: a trail belongs to a handle, not to a transform,
// so it cannot jump when the entity is reused.
//
// A trail takes its look from the trail settings of a particle effect. It is
// not tied to that effect's particles in any other way.
class TrailSet {
 public:
  struct Trail {
    AssetHandle effect;
    TrailSettings settings;
    float width = 1.0f;
    glm::vec4 tint{1.0f};
    // Stable for the trail's life, for random picks in its curves.
    uint32_t seed = 0;
    // Where the trail is now: the head of the ribbon, ahead of the stored
    // points. Not kept once the trail is stopped.
    glm::vec3 head{0.0f};
    bool has_head = false;

    uint32_t count() const { return count_; }

    // index 0 is the newest stored point.
    const glm::vec3& position(uint32_t index) const;
    float birth_time(uint32_t index) const;

   private:
    friend class TrailSet;

    struct Point {
      glm::vec3 position;
      float birth_time;
    };

    std::vector<Point> points_;  // ring of settings.max_points
    uint32_t next_ = 0;
    uint32_t count_ = 0;
    uint32_t generation_ = 0;
    bool in_use_ = false;
    bool stopped_ = false;
  };

  TrailHandle Begin(AssetHandle effect, const TrailSettings& settings,
                    float width, const glm::vec4& tint);

  // Moves the trail to a position. A point is stored once the trail has
  // moved the minimum distance; past the cap the oldest point is dropped.
  void Append(TrailHandle handle, const glm::vec3& position);

  // Ends the trail where it is. What is there fades out in place, after
  // which the trail is gone. To break a trail on a teleport, stop it and
  // begin another.
  void Stop(TrailHandle handle);

  // Removes the trail at once.
  void Clear(TrailHandle handle);
  void ClearAll();

  bool IsAlive(TrailHandle handle) const;

  // Ages every trail, drops points that outlived it, and frees stopped
  // trails that have faded.
  void Update(float delta_time);

  float clock() const { return clock_; }

  uint32_t live_count() const { return live_count_; }

  // Calls fn(const Trail&) for every trail there is something to draw of.
  template <typename Fn>
  void ForEach(Fn&& fn) const {
    for (const Trail& trail : trails_) {
      if (trail.in_use_ && (trail.count_ > 0)) {
        fn(trail);
      }
    }
  }

  // The ribbon of a trail, head to tail, with u the age of each node over
  // the trail's lifetime. Width and color are left for the caller, who
  // knows the look.
  void BuildNodes(const Trail& trail, std::vector<RibbonNode>& nodes) const;

 private:
  Trail* Find(TrailHandle handle);
  const Trail* Find(TrailHandle handle) const;
  void Free(Trail& trail);

  std::vector<Trail> trails_;
  std::vector<uint32_t> free_;
  float clock_ = 0.0f;
  uint32_t live_count_ = 0;
  uint32_t next_seed_ = 1;
};

}  // namespace wiesel
