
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

#include <chrono>
#include <cstdint>
#include <deque>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wiesel {

// Things of a frame that are counted and not timed.
struct FrameCounts {
  uint32_t draw_calls = 0;
  uint32_t triangles = 0;
  uint32_t lights = 0;
  uint32_t particles = 0;
  uint32_t garbage_collections = 0;
};

// Where the time of the frames goes, on the main thread and on the graphics
// card. The time of a frame is split into zones that lie in each other, and
// the last seconds are kept.
//
// Only the main thread may open zones. While it is off a zone costs a single
// check. Parts of the engine use ProfileScope and scripts Profiler.
class FrameProfiler {
 public:
  using ZoneId = uint32_t;
  static constexpr ZoneId kNoZone = UINT32_MAX;
  static constexpr float kHistorySeconds = 10.0f;
  static constexpr size_t kMaxFrames = 4000;
  // Names can come from scripts. What is over this is not measured.
  static constexpr size_t kMaxZones = 1024;

  struct Zone {
    std::string name;
    ZoneId parent = kNoZone;
    uint32_t depth = 0;
    // Waiting for the display or the graphics card, which is no work.
    bool waits = false;
    std::vector<ZoneId> children;
  };

  struct Sample {
    float cpu_ms = 0.0f;
    float gpu_ms = 0.0f;
    uint32_t calls = 0;
  };

  struct Frame {
    uint64_t id = 0;
    float time_ms = 0.0f;
    // Without the waits.
    float cpu_ms = 0.0f;
    // Known a few frames later, 0 until then.
    float gpu_ms = 0.0f;
    FrameCounts counts;
    std::vector<Sample> zones;  // by ZoneId, may be shorter than the zones
  };

  // The average of some frames.
  struct Summary {
    size_t frames = 0;
    Frame average;
  };

  // From the next frame on. Turning it on starts a new history.
  void SetEnabled(bool enabled) { wanted_ = enabled; }

  bool IsEnabled() const { return wanted_; }

  // Whether this frame is measured.
  bool recording() const { return recording_; }

  // Between two frames, when no zone is open.
  void NextFrame() { NextFrame(Clock::now()); }

  void SetCounts(const FrameCounts& counts) { current_.counts = counts; }

  // The zones that are open. End takes this back.
  size_t open_zones() const { return open_.size(); }

  // Zones of the same name in the same place are one, which adds up.
  void Begin(std::string_view name, bool waits = false);
  // Ends zones until only `open_zones` are left.
  void End(size_t open_zones);

  // For scripts, which may forget to end a zone or end one too many. They
  // only reach the zones opened since the innermost ProfileScope.
  void EndInner();
  size_t SetFloor(size_t open_zones) {
    return std::exchange(floor_, open_zones);
  }

  // For times from the graphics card, which come later.
  ZoneId current_zone() const {
    return open_.empty() ? kNoZone : open_.back().zone;
  }

  uint64_t frame_id() const { return current_.id; }

  void AddGpuTime(uint64_t frame_id, ZoneId zone, float ms);
  void SetGpuFrameTime(uint64_t frame_id, float ms);

  const std::vector<Zone>& zones() const { return zones_; }
  // The zones that lie in no other.
  const std::vector<ZoneId>& roots() const { return roots_; }

  // The last seconds, oldest first and without the running frame.
  const std::deque<Frame>& history() const { return history_; }

  // Over the last `seconds` of the history.
  Summary Summarize(float seconds) const;
  // Null without a history.
  const Frame* FindSlowest(float seconds) const;

  // The history as text for somebody to read: what a frame costs on average,
  // the slowest frames zone by zone, and every frame as a table.
  std::string Report() const;

 private:
  using Clock = std::chrono::steady_clock;

  struct OpenZone {
    ZoneId zone;
    Clock::time_point start;
  };

  void NextFrame(Clock::time_point now);
  ZoneId FindZone(std::string_view name, bool waits);
  Frame* FindFrame(uint64_t id);
  // With what is `usual` next to it, unless that is null.
  void AppendZones(std::string& out, const std::vector<ZoneId>& zones,
                   const Frame& frame, const Frame* usual) const;

  bool wanted_ = false;
  bool recording_ = false;
  std::vector<Zone> zones_;
  std::vector<ZoneId> roots_;
  std::vector<OpenZone> open_;
  size_t floor_ = 0;
  Frame current_;
  Clock::time_point frame_start_;
  std::deque<Frame> history_;
  float history_ms_ = 0.0f;
};

}  // namespace wiesel
