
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

#include "debug/w_frame_profiler.h"
#include "w_engine.h"

namespace wiesel {

// A zone of the engine's FrameProfiler for as long as it exists. For the main
// thread only.
class ProfileScope {
 public:
  explicit ProfileScope(std::string_view name) : ProfileScope(name, false) {}

  // The time in it is spent waiting and not working.
  static ProfileScope Waiting(std::string_view name) {
    return ProfileScope(name, true);
  }

  ~ProfileScope() {
    if (measured_) {
      FrameProfiler& profiler = Engine::profiler();
      profiler.End(open_before_);
      profiler.SetFloor(floor_before_);
    }
  }

  ProfileScope(const ProfileScope&) = delete;
  ProfileScope& operator=(const ProfileScope&) = delete;

 private:
  ProfileScope(std::string_view name, bool waits) {
    FrameProfiler& profiler = Engine::profiler();
    if (profiler.recording()) {
      measured_ = true;
      open_before_ = profiler.open_zones();
      profiler.Begin(name, waits);
      floor_before_ = profiler.SetFloor(open_before_ + 1);
    }
  }

  bool measured_ = false;
  size_t open_before_ = 0;
  size_t floor_before_ = 0;
};

}  // namespace wiesel
