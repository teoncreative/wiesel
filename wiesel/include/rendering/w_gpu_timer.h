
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

#include <vulkan/vulkan.h>

#include <vector>

#include "debug/w_frame_profiler.h"

namespace wiesel {

// Times zones of the FrameProfiler on the graphics card. The times of a frame
// are read when its slot comes around again, which is when the card is known
// to be done with it, so nothing ever waits for them.
//
// The card works on several things at once. A zone is given the time from
// when everything before it was done until it is done itself, so zones add up
// to the time of the frame. They must not lie in each other.
class GpuTimer {
 public:
  static constexpr uint32_t kNotTimed = UINT32_MAX;

  GpuTimer(VkPhysicalDevice physical_device, VkDevice device,
           uint32_t queue_family, uint32_t frames_in_flight);
  ~GpuTimer();

  GpuTimer(const GpuTimer&) = delete;
  GpuTimer& operator=(const GpuTimer&) = delete;

  // Outside of rendering, after the fence of the frame slot was waited for.
  void BeginFrame(VkCommandBuffer cmd, uint32_t frame_slot);
  void EndFrame(VkCommandBuffer cmd);

  // For the zone that is open. End takes what Begin returned.
  uint32_t Begin(VkCommandBuffer cmd);
  void End(VkCommandBuffer cmd, uint32_t span);

 private:
  // The first one is the whole frame. Past the last nothing is timed.
  static constexpr uint32_t kMaxSpans = 512;

  struct FrameSlot {
    VkQueryPool pool = VK_NULL_HANDLE;
    uint64_t frame_id = 0;
    // Each has two queries, its start and its end.
    std::vector<FrameProfiler::ZoneId> spans;
  };

  uint32_t Begin(VkCommandBuffer cmd, FrameProfiler::ZoneId zone);
  void Read(FrameSlot& slot);

  VkDevice device_;
  float period_ns_ = 0.0f;
  uint64_t valid_bits_ = 0;  // none when the card cannot do it
  std::vector<FrameSlot> slots_;
  FrameSlot* current_ = nullptr;  // null while nothing is timed
};

// Times what is recorded while it exists, for the zone that is open.
class GpuTimerScope {
 public:
  GpuTimerScope(GpuTimer& timer, VkCommandBuffer cmd)
      : timer_(timer), cmd_(cmd), span_(timer.Begin(cmd)) {}
  ~GpuTimerScope() { timer_.End(cmd_, span_); }

  GpuTimerScope(const GpuTimerScope&) = delete;
  GpuTimerScope& operator=(const GpuTimerScope&) = delete;

 private:
  GpuTimer& timer_;
  VkCommandBuffer cmd_;
  uint32_t span_;
};

}  // namespace wiesel
