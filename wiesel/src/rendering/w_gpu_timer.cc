
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "rendering/w_gpu_timer.h"

#include "w_engine.h"

namespace wiesel {

GpuTimer::GpuTimer(VkPhysicalDevice physical_device, VkDevice device,
                   uint32_t queue_family, uint32_t frames_in_flight)
    : device_(device), slots_(frames_in_flight) {
  VkPhysicalDeviceProperties properties;
  vkGetPhysicalDeviceProperties(physical_device, &properties);
  period_ns_ = properties.limits.timestampPeriod;

  uint32_t count = 0;
  vkGetPhysicalDeviceQueueFamilyProperties(physical_device, &count, nullptr);
  std::vector<VkQueueFamilyProperties> families(count);
  vkGetPhysicalDeviceQueueFamilyProperties(physical_device, &count,
                                           families.data());
  const uint32_t bits = families[queue_family].timestampValidBits;
  valid_bits_ = bits >= 64 ? UINT64_MAX : (uint64_t{1} << bits) - 1;
}

GpuTimer::~GpuTimer() {
  for (const FrameSlot& slot : slots_) {
    vkDestroyQueryPool(device_, slot.pool, nullptr);
  }
}

void GpuTimer::BeginFrame(VkCommandBuffer cmd, uint32_t frame_slot) {
  FrameSlot& slot = slots_[frame_slot];
  Read(slot);
  current_ = nullptr;
  if (!Engine::profiler().recording() || valid_bits_ == 0) {
    return;
  }
  if (slot.pool == VK_NULL_HANDLE) {
    VkQueryPoolCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO;
    info.queryType = VK_QUERY_TYPE_TIMESTAMP;
    info.queryCount = kMaxSpans * 2;
    WIESEL_CHECK_VKRESULT(
        vkCreateQueryPool(device_, &info, nullptr, &slot.pool));
  }
  vkCmdResetQueryPool(cmd, slot.pool, 0, kMaxSpans * 2);
  slot.frame_id = Engine::profiler().frame_id();
  current_ = &slot;
  Begin(cmd, FrameProfiler::kNoZone);
}

void GpuTimer::EndFrame(VkCommandBuffer cmd) {
  End(cmd, 0);
  current_ = nullptr;
}

uint32_t GpuTimer::Begin(VkCommandBuffer cmd) {
  return Begin(cmd, Engine::profiler().current_zone());
}

uint32_t GpuTimer::Begin(VkCommandBuffer cmd, FrameProfiler::ZoneId zone) {
  if (current_ == nullptr || current_->spans.size() >= kMaxSpans) {
    return kNotTimed;
  }
  const uint32_t span = static_cast<uint32_t>(current_->spans.size());
  current_->spans.push_back(zone);
  vkCmdWriteTimestamp2(cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                       current_->pool, span * 2);
  return span;
}

void GpuTimer::End(VkCommandBuffer cmd, uint32_t span) {
  if (current_ != nullptr && span != kNotTimed) {
    vkCmdWriteTimestamp2(cmd, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                         current_->pool, span * 2 + 1);
  }
}

void GpuTimer::Read(FrameSlot& slot) {
  if (slot.spans.empty()) {
    return;
  }
  struct Query {
    uint64_t time;
    uint64_t available;
  };
  std::vector<Query> queries(slot.spans.size() * 2);
  // One that was never written, since the frame was given up, is only not
  // available.
  const VkResult result = vkGetQueryPoolResults(
      device_, slot.pool, 0, static_cast<uint32_t>(queries.size()),
      queries.size() * sizeof(Query), queries.data(), sizeof(Query),
      VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WITH_AVAILABILITY_BIT);
  if (result == VK_SUCCESS || result == VK_NOT_READY) {
    for (size_t span = 0; span < slot.spans.size(); span++) {
      const Query& start = queries[span * 2];
      const Query& end = queries[span * 2 + 1];
      if (start.available == 0 || end.available == 0) {
        continue;
      }
      const uint64_t ticks = (end.time - start.time) & valid_bits_;
      const float ms = static_cast<float>(ticks) * period_ns_ / 1e6f;
      if (span == 0) {
        Engine::profiler().SetGpuFrameTime(slot.frame_id, ms);
      } else {
        Engine::profiler().AddGpuTime(slot.frame_id, slot.spans[span], ms);
      }
    }
  }
  slot.spans.clear();
}

}  // namespace wiesel
