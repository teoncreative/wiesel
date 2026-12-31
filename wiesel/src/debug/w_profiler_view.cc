
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "debug/w_profiler_view.h"

#include <imgui.h>

#include <algorithm>
#include <format>
#include <iterator>
#include <string>

#include "w_engine.h"

namespace wiesel {

namespace {

constexpr float kRefreshSeconds = 0.5f;
constexpr float kRecentSeconds = 1.0f;
constexpr float kSlowestSeconds = 5.0f;
// Zones that are never over it are summed up in one row.
constexpr float kMinorMs = 0.03f;

constexpr ImVec4 kGood = {0.5f, 0.85f, 0.55f, 1.0f};
constexpr ImVec4 kFair = {1.0f, 0.8f, 0.3f, 1.0f};
constexpr ImVec4 kBad = {1.0f, 0.42f, 0.38f, 1.0f};

void Text(const std::string& text) {
  ImGui::TextUnformatted(text.c_str());
}

FrameProfiler::Sample SampleOf(const FrameProfiler::Frame& frame,
                               FrameProfiler::ZoneId zone) {
  return zone < frame.zones.size() ? frame.zones[zone]
                                   : FrameProfiler::Sample{};
}

bool IsMinor(const FrameProfiler::Sample& sample) {
  return sample.cpu_ms < kMinorMs && sample.gpu_ms < kMinorMs;
}

void RightCell(const std::string& text) {
  ImGui::TableNextColumn();
  ImGui::SetCursorPosX(ImGui::GetCursorPosX() +
                       ImGui::GetContentRegionAvail().x -
                       ImGui::CalcTextSize(text.c_str()).x);
  Text(text);
}

void TimeCell(float ms) {
  if (ms < 0.005f) {
    ImGui::TableNextColumn();
    return;
  }
  const std::string text = std::format("{:.2f}", ms);
  if (ms >= 1.0f) {
    ImGui::PushStyleColor(ImGuiCol_Text, ms >= 4.0f ? kBad : kFair);
    RightCell(text);
    ImGui::PopStyleColor();
  } else {
    RightCell(text);
  }
}

void Row(const std::string& name, uint32_t depth,
         const FrameProfiler::Sample& recent,
         const FrameProfiler::Sample& slowest) {
  ImGui::TableNextRow();
  ImGui::TableNextColumn();
  ImGui::SetCursorPosX(ImGui::GetCursorPosX() +
                       static_cast<float>(depth) * ImGui::GetFontSize() *
                           0.8f);
  Text(name);
  TimeCell(recent.cpu_ms);
  TimeCell(recent.gpu_ms);
  TimeCell(slowest.cpu_ms);
  TimeCell(slowest.gpu_ms);
}

// 1234567 as 1.23M
std::string Short(uint32_t number) {
  if (number >= 1'000'000) {
    return std::format("{:.2f}M", number / 1e6f);
  }
  return number >= 10'000 ? std::format("{:.0f}k", number / 1e3f)
                          : std::to_string(number);
}

}  // namespace

void ProfilerView::Refresh() {
  if (ImGui::GetTime() < next_refresh_) {
    return;
  }
  next_refresh_ = ImGui::GetTime() + kRefreshSeconds;
  recent_ = Engine::profiler().Summarize(kRecentSeconds);
  if (const FrameProfiler::Frame* slowest =
          Engine::profiler().FindSlowest(kSlowestSeconds)) {
    slowest_ = *slowest;
  }
}

void ProfilerView::DrawSummary() {
  Refresh();
  if (recent_.frames == 0) {
    ImGui::TextDisabled("Measuring...");
    return;
  }
  const FrameProfiler::Frame& frame = recent_.average;
  Text(std::format("{:.0f} FPS   {:.2f} ms   slowest {:.1f} ms",
                   1000.0f / std::max(frame.time_ms, 0.001f), frame.time_ms,
                   slowest_.time_ms));
  Text(std::format("CPU {:.2f} ms   GPU {:.2f} ms", frame.cpu_ms,
                   frame.gpu_ms));
  DrawFrames();
  const FrameCounts& counts = frame.counts;
  Text(std::format("{} draws   {} triangles   {} lights   {} particles   GC {}",
                   counts.draw_calls, Short(counts.triangles), counts.lights,
                   Short(counts.particles), counts.garbage_collections));
}

void ProfilerView::DrawFrames() const {
  static constexpr float kTopMs = 40.0f;
  static constexpr float kMarksMs[] = {1000.0f / 60.0f, 1000.0f / 30.0f};
  const std::deque<FrameProfiler::Frame>& history =
      Engine::profiler().history();
  const float bar = std::max(ImGui::GetFontSize() / 8.0f, 1.0f);
  const ImVec2 size = {ImGui::GetContentRegionAvail().x,
                       ImGui::GetFontSize() * 3.5f};
  const ImVec2 at = ImGui::GetCursorScreenPos();
  const float bottom = at.y + size.y;
  ImDrawList& draw = *ImGui::GetWindowDrawList();
  draw.AddRectFilled(at, {at.x + size.x, bottom}, IM_COL32(0, 0, 0, 90));
  const size_t bars =
      std::min(static_cast<size_t>(size.x / bar), history.size());
  for (size_t i = 0; i < bars; i++) {
    const float ms = history[history.size() - 1 - i].time_ms;
    const ImVec4& color = ms > kMarksMs[1]   ? kBad
                          : ms > kMarksMs[0] ? kFair
                                             : kGood;
    const float right = at.x + size.x - static_cast<float>(i) * bar;
    const float height = std::min(ms / kTopMs, 1.0f) * size.y;
    draw.AddRectFilled({right - bar, bottom - height}, {right, bottom},
                       ImGui::ColorConvertFloat4ToU32(color));
  }
  for (float ms : kMarksMs) {
    const float y = bottom - ms / kTopMs * size.y;
    draw.AddLine({at.x, y}, {at.x + size.x, y}, IM_COL32(255, 255, 255, 60));
  }
  ImGui::Dummy(size);
}

void ProfilerView::DrawZones() {
  Refresh();
  if (!ImGui::BeginTable("Zones", 5, ImGuiTableFlags_RowBg)) {
    return;
  }
  static constexpr const char* kTimes[] = {"CPU", "GPU", "slow CPU",
                                           "slow GPU"};
  const float width = ImGui::CalcTextSize(kTimes[3]).x;
  ImGui::TableSetupColumn("Zone", ImGuiTableColumnFlags_WidthStretch);
  for (const char* name : kTimes) {
    ImGui::TableSetupColumn(name, ImGuiTableColumnFlags_WidthFixed, width);
  }
  ImGui::TableNextRow(ImGuiTableRowFlags_Headers);
  ImGui::TableNextColumn();
  Text("ms");
  for (const char* name : kTimes) {
    RightCell(name);
  }
  DrawZoneRows(Engine::profiler().roots());
  ImGui::EndTable();
}

void ProfilerView::DrawZoneRows(
    const std::vector<FrameProfiler::ZoneId>& zones) const {
  FrameProfiler::Sample minor;
  FrameProfiler::Sample minor_slowest;
  int minor_count = 0;
  uint32_t depth = 0;
  for (FrameProfiler::ZoneId id : zones) {
    const FrameProfiler::Zone& zone = Engine::profiler().zones()[id];
    const FrameProfiler::Sample recent = SampleOf(recent_.average, id);
    const FrameProfiler::Sample slowest = SampleOf(slowest_, id);
    depth = zone.depth;
    if (IsMinor(recent) && IsMinor(slowest)) {
      minor.cpu_ms += recent.cpu_ms;
      minor.gpu_ms += recent.gpu_ms;
      minor_slowest.cpu_ms += slowest.cpu_ms;
      minor_slowest.gpu_ms += slowest.gpu_ms;
      minor_count += recent.calls + slowest.calls > 0 ? 1 : 0;
      continue;
    }
    Row(recent.calls > 1 ? std::format("{} x{}", zone.name, recent.calls)
                         : zone.name,
        depth, recent, slowest);
    DrawZoneRows(zone.children);
  }
  if (minor_count > 0) {
    ImGui::PushStyleColor(ImGuiCol_Text,
                          ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    Row(std::format("{} more", minor_count), depth, minor, minor_slowest);
    ImGui::PopStyleColor();
  }
}

}  // namespace wiesel
