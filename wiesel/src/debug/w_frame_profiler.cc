
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "debug/w_frame_profiler.h"

#include <algorithm>
#include <format>
#include <iterator>

namespace wiesel {

namespace {

float Milliseconds(std::chrono::steady_clock::duration time) {
  return std::chrono::duration<float, std::milli>(time).count();
}

FrameProfiler::Sample SampleOf(const FrameProfiler::Frame& frame,
                               FrameProfiler::ZoneId zone) {
  return zone < frame.zones.size() ? frame.zones[zone]
                                   : FrameProfiler::Sample{};
}

}  // namespace

void FrameProfiler::NextFrame(Clock::time_point now) {
  if (recording_) {
    End(0);
    current_.time_ms = Milliseconds(now - frame_start_);
    float waited = 0.0f;
    for (ZoneId zone = 0; zone < current_.zones.size(); zone++) {
      if (zones_[zone].waits) {
        waited += current_.zones[zone].cpu_ms;
      }
    }
    current_.cpu_ms = std::max(current_.time_ms - waited, 0.0f);
    history_ms_ += current_.time_ms;
    history_.push_back(std::move(current_));
    // Its memory goes on to the next frame.
    current_ = {.id = history_.back().id + 1};
    while (history_.size() > 1 &&
           (history_.size() > kMaxFrames ||
            history_ms_ - history_.front().time_ms >
                kHistorySeconds * 1000.0f)) {
      history_ms_ -= history_.front().time_ms;
      current_.zones = std::move(history_.front().zones);
      history_.pop_front();
    }
    current_.zones.assign(zones_.size(), {});
  } else if (wanted_) {
    history_.clear();
    history_ms_ = 0.0f;
    // Times of the graphics card for a history before may still come.
    current_ = {.id = current_.id + 1};
  }
  recording_ = wanted_;
  frame_start_ = now;
}

FrameProfiler::ZoneId FrameProfiler::FindZone(std::string_view name,
                                              bool waits) {
  const ZoneId parent = current_zone();
  const std::vector<ZoneId>& siblings =
      parent == kNoZone ? roots_ : zones_[parent].children;
  for (ZoneId zone : siblings) {
    if (zones_[zone].name == name) {
      return zone;
    }
  }
  if (zones_.size() >= kMaxZones) {
    return kNoZone;
  }
  const ZoneId added = static_cast<ZoneId>(zones_.size());
  zones_.push_back({.name = std::string(name),
                    .parent = parent,
                    .depth = parent == kNoZone ? 0 : zones_[parent].depth + 1,
                    .waits = waits});
  (parent == kNoZone ? roots_ : zones_[parent].children).push_back(added);
  return added;
}

void FrameProfiler::Begin(std::string_view name, bool waits) {
  if (!recording_) {
    return;
  }
  // What is in a zone that found no room has none either.
  const bool no_room = !open_.empty() && open_.back().zone == kNoZone;
  const ZoneId zone = no_room ? kNoZone : FindZone(name, waits);
  open_.push_back({zone, Clock::now()});
}

void FrameProfiler::End(size_t open_zones) {
  if (open_.size() <= open_zones) {
    return;
  }
  const Clock::time_point now = Clock::now();
  while (open_.size() > open_zones) {
    const OpenZone ended = open_.back();
    open_.pop_back();
    if (ended.zone == kNoZone) {
      continue;
    }
    if (current_.zones.size() <= ended.zone) {
      current_.zones.resize(zones_.size());
    }
    Sample& sample = current_.zones[ended.zone];
    sample.cpu_ms += Milliseconds(now - ended.start);
    sample.calls++;
  }
}

void FrameProfiler::EndInner() {
  if (open_.size() > floor_) {
    End(open_.size() - 1);
  }
}

FrameProfiler::Frame* FrameProfiler::FindFrame(uint64_t id) {
  if (id == current_.id) {
    return &current_;
  }
  if (history_.empty() || id < history_.front().id ||
      id > history_.back().id) {
    return nullptr;
  }
  return &history_[id - history_.front().id];
}

void FrameProfiler::AddGpuTime(uint64_t frame_id, ZoneId zone, float ms) {
  Frame* frame = FindFrame(frame_id);
  if (frame == nullptr || zone >= zones_.size()) {
    return;
  }
  if (frame->zones.size() <= zone) {
    frame->zones.resize(zones_.size());
  }
  // Everything around it took the time as well.
  for (ZoneId at = zone; at != kNoZone; at = zones_[at].parent) {
    frame->zones[at].gpu_ms += ms;
  }
}

void FrameProfiler::SetGpuFrameTime(uint64_t frame_id, float ms) {
  if (Frame* frame = FindFrame(frame_id)) {
    frame->gpu_ms = ms;
  }
}

FrameProfiler::Summary FrameProfiler::Summarize(float seconds) const {
  Summary summary;
  Frame& average = summary.average;
  average.zones.resize(zones_.size());
  float covered = 0.0f;
  size_t gpu_frames = 0;
  uint64_t draw_calls = 0;
  uint64_t triangles = 0;
  uint64_t lights = 0;
  uint64_t particles = 0;
  for (auto frame = history_.rbegin();
       frame != history_.rend() && covered < seconds * 1000.0f; ++frame) {
    covered += frame->time_ms;
    summary.frames++;
    average.cpu_ms += frame->cpu_ms;
    average.gpu_ms += frame->gpu_ms;
    gpu_frames += frame->gpu_ms > 0.0f ? 1 : 0;
    for (size_t zone = 0; zone < frame->zones.size(); zone++) {
      average.zones[zone].cpu_ms += frame->zones[zone].cpu_ms;
      average.zones[zone].gpu_ms += frame->zones[zone].gpu_ms;
      average.zones[zone].calls += frame->zones[zone].calls;
    }
    draw_calls += frame->counts.draw_calls;
    triangles += frame->counts.triangles;
    lights += frame->counts.lights;
    particles += frame->counts.particles;
    average.counts.garbage_collections += frame->counts.garbage_collections;
  }
  if (summary.frames == 0) {
    return summary;
  }
  const float share = 1.0f / static_cast<float>(summary.frames);
  // The newest frames have no times from the graphics card yet.
  const float gpu_share =
      gpu_frames > 0 ? 1.0f / static_cast<float>(gpu_frames) : 0.0f;
  average.time_ms = covered * share;
  average.cpu_ms *= share;
  average.gpu_ms *= gpu_share;
  for (Sample& sample : average.zones) {
    sample.cpu_ms *= share;
    sample.gpu_ms *= gpu_share;
    sample.calls = static_cast<uint32_t>(
        (sample.calls + summary.frames - 1) / summary.frames);
  }
  average.counts.draw_calls =
      static_cast<uint32_t>(draw_calls / summary.frames);
  average.counts.triangles = static_cast<uint32_t>(triangles / summary.frames);
  average.counts.lights = static_cast<uint32_t>(lights / summary.frames);
  average.counts.particles = static_cast<uint32_t>(particles / summary.frames);
  return summary;
}

const FrameProfiler::Frame* FrameProfiler::FindSlowest(float seconds) const {
  const Frame* slowest = nullptr;
  float covered = 0.0f;
  for (auto frame = history_.rbegin();
       frame != history_.rend() && covered < seconds * 1000.0f; ++frame) {
    covered += frame->time_ms;
    if (slowest == nullptr || frame->time_ms > slowest->time_ms) {
      slowest = &*frame;
    }
  }
  return slowest;
}

void FrameProfiler::AppendZones(std::string& out,
                                const std::vector<ZoneId>& zones,
                                const Frame& frame, const Frame* usual) const {
  std::vector<ZoneId> sorted = zones;
  std::ranges::stable_sort(sorted, std::ranges::greater{}, [&](ZoneId zone) {
    return SampleOf(frame, zone).cpu_ms;
  });
  auto line = std::back_inserter(out);
  for (ZoneId zone : sorted) {
    const Sample sample = SampleOf(frame, zone);
    const Sample before = usual != nullptr ? SampleOf(*usual, zone) : Sample{};
    if (sample.calls == 0 && before.calls == 0) {
      continue;
    }
    const std::string name =
        std::string(zones_[zone].depth * 2, ' ') + zones_[zone].name;
    if (usual != nullptr) {
      std::format_to(line, "{:<44}{:>9.3f}{:>9.3f}{:>9.3f}{:>9.3f}{:>7}\n",
                     name, sample.cpu_ms, before.cpu_ms, sample.gpu_ms,
                     before.gpu_ms, sample.calls);
    } else {
      std::format_to(line, "{:<44}{:>9.3f}{:>9.3f}{:>7}\n", name,
                     sample.cpu_ms, sample.gpu_ms, sample.calls);
    }
    AppendZones(out, zones_[zone].children, frame, usual);
  }
}

std::string FrameProfiler::Report() const {
  static constexpr size_t kSlowFrames = 5;
  std::string out;
  auto line = std::back_inserter(out);
  const Summary all = Summarize(kHistorySeconds);
  if (all.frames == 0) {
    return "Nothing was measured.\n";
  }
  std::format_to(line,
                 "{} frames in {:.1f} s, {:.2f} ms each ({:.0f} FPS), "
                 "slowest {:.2f} ms\n"
                 "Work on the processor {:.2f} ms, on the graphics card "
                 "{:.2f} ms\n"
                 "{} draw calls, {} triangles, {} lights, {} particles, {} "
                 "garbage collections\n\n",
                 all.frames,
                 all.average.time_ms * static_cast<float>(all.frames) / 1000,
                 all.average.time_ms, 1000.0f / all.average.time_ms,
                 FindSlowest(kHistorySeconds)->time_ms, all.average.cpu_ms, all.average.gpu_ms,
                 all.average.counts.draw_calls, all.average.counts.triangles,
                 all.average.counts.lights, all.average.counts.particles,
                 all.average.counts.garbage_collections);
  std::format_to(line, "{:<44}{:>9}{:>9}{:>7}\n", "AVERAGE FRAME, in ms", "cpu",
                 "gpu", "calls");
  AppendZones(out, roots_, all.average, nullptr);

  std::vector<const Frame*> slow;
  for (const Frame& frame : history_) {
    slow.push_back(&frame);
  }
  std::ranges::stable_sort(slow, std::ranges::greater{}, &Frame::time_ms);
  slow.resize(std::min(slow.size(), kSlowFrames));
  for (const Frame* frame : slow) {
    std::format_to(line,
                   "\nFRAME {}, {:.2f} ms, cpu {:.2f}, gpu {:.2f}, {} garbage "
                   "collections\n",
                   frame->id - history_.front().id, frame->time_ms,
                   frame->cpu_ms, frame->gpu_ms,
                   frame->counts.garbage_collections);
    std::format_to(line, "{:<44}{:>9}{:>9}{:>9}{:>9}{:>7}\n", "", "cpu",
                   "usual", "gpu", "usual", "calls");
    AppendZones(out, roots_, *frame, &all.average);
  }

  std::format_to(line,
                 "\nEVERY FRAME\nframe,ms,cpu,gpu,draw_calls,triangles,lights,"
                 "particles,garbage_collections\n");
  for (const Frame& frame : history_) {
    std::format_to(line, "{},{:.2f},{:.2f},{:.2f},{},{},{},{},{}\n",
                   frame.id - history_.front().id, frame.time_ms, frame.cpu_ms,
                   frame.gpu_ms, frame.counts.draw_calls,
                   frame.counts.triangles, frame.counts.lights,
                   frame.counts.particles, frame.counts.garbage_collections);
  }
  return out;
}

}  // namespace wiesel
