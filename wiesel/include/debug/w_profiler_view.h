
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

#include <vector>

#include "debug/w_frame_profiler.h"

namespace wiesel {

// Shows what the FrameProfiler measured, inside of any window of ImGui.
class ProfilerView {
 public:
  // The averages of the last second and the last frames as bars.
  void DrawSummary();
  // Every zone, next to what it cost in the slowest of the last frames.
  void DrawZones();

 private:
  // Numbers that change with every frame cannot be read.
  void Refresh();
  void DrawFrames() const;
  void DrawZoneRows(const std::vector<FrameProfiler::ZoneId>& zones) const;

  FrameProfiler::Summary recent_;
  FrameProfiler::Frame slowest_;
  double next_refresh_ = 0.0;
};

}  // namespace wiesel
