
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

#include <chrono>
#include <thread>

#include "debug/w_profile_scope.h"
#include "w_test.h"

using namespace wiesel;

namespace {

void Work(int milliseconds) {
  std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));
}

FrameProfiler::ZoneId Find(const FrameProfiler& profiler,
                           std::string_view name) {
  for (FrameProfiler::ZoneId id = 0; id < profiler.zones().size(); id++) {
    if (profiler.zones()[id].name == name) {
      return id;
    }
  }
  return FrameProfiler::kNoZone;
}

// The engine's own profiler, off and empty again at the end.
struct EngineProfiler {
  EngineProfiler() {
    profiler.SetEnabled(true);
    profiler.NextFrame();
  }

  ~EngineProfiler() {
    profiler.SetEnabled(false);
    profiler.NextFrame();
  }

  FrameProfiler& profiler = Engine::profiler();
};

}  // namespace

WIESEL_TEST(ProfilerMeasuresNothingWhileItIsOff) {
  FrameProfiler profiler;
  profiler.NextFrame();
  profiler.Begin("Update");
  EXPECT_TRUE(profiler.open_zones() == 0);
  profiler.End(0);
  profiler.NextFrame();
  EXPECT_TRUE(profiler.zones().empty() && profiler.history().empty());

  // Turned on in the middle of a frame it starts with the next one.
  profiler.SetEnabled(true);
  EXPECT_TRUE(!profiler.recording());
  profiler.NextFrame();
  EXPECT_TRUE(profiler.recording());
}

WIESEL_TEST(ProfilerAddsUpZonesOfTheSameNameInTheSamePlace) {
  FrameProfiler profiler;
  profiler.SetEnabled(true);
  profiler.NextFrame();
  profiler.Begin("Update");
  for (int i = 0; i < 3; i++) {
    profiler.Begin("Foe");
    Work(2);
    profiler.End(1);
  }
  profiler.End(0);
  // The same name somewhere else is another zone.
  profiler.Begin("Foe");
  profiler.End(0);
  profiler.Begin("Display", true);
  Work(5);
  profiler.End(0);
  profiler.SetCounts({.draw_calls = 7});
  profiler.NextFrame();

  EXPECT_TRUE(profiler.zones().size() == 4 && profiler.roots().size() == 3);
  const FrameProfiler::ZoneId update = Find(profiler, "Update");
  const FrameProfiler::ZoneId foe = Find(profiler, "Foe");
  EXPECT_TRUE(profiler.zones()[foe].parent == update);
  EXPECT_TRUE(profiler.zones()[foe].depth == 1);
  EXPECT_TRUE(profiler.history().size() == 1);
  const FrameProfiler::Frame& frame = profiler.history().front();
  EXPECT_TRUE(frame.zones[foe].calls == 3 && frame.zones[foe].cpu_ms >= 6.0f);
  EXPECT_TRUE(frame.zones[update].cpu_ms >= frame.zones[foe].cpu_ms);
  EXPECT_TRUE(frame.counts.draw_calls == 7);
  // Waiting is no work.
  EXPECT_TRUE(frame.time_ms >= 11.0f);
  EXPECT_TRUE(frame.cpu_ms <= frame.time_ms - 5.0f);
}

WIESEL_TEST(ProfilerPutsLateGpuTimesIntoTheirFrame) {
  FrameProfiler profiler;
  profiler.SetEnabled(true);
  profiler.NextFrame();
  const uint64_t first = profiler.frame_id();
  for (int i = 0; i < 4; i++) {
    profiler.Begin("Render");
    profiler.Begin("Shadows");
    profiler.End(0);
    profiler.NextFrame();
  }
  const FrameProfiler::ZoneId shadows = Find(profiler, "Shadows");
  profiler.AddGpuTime(first + 1, shadows, 2.0f);
  profiler.AddGpuTime(first + 1, shadows, 0.5f);
  profiler.SetGpuFrameTime(first + 1, 3.0f);
  // Of frames nobody knows any more, and of no zone.
  profiler.AddGpuTime(first + 99, shadows, 5.0f);
  profiler.SetGpuFrameTime(first - 1, 5.0f);
  profiler.AddGpuTime(first, FrameProfiler::kNoZone, 5.0f);

  const auto& history = profiler.history();
  EXPECT_TRUE(history.size() == 4);
  EXPECT_NEAR(history[1].zones[shadows].gpu_ms, 2.5f, 1e-5f);
  EXPECT_NEAR(history[1].zones[Find(profiler, "Render")].gpu_ms, 2.5f, 1e-5f);
  EXPECT_NEAR(history[1].gpu_ms, 3.0f, 1e-5f);
  EXPECT_NEAR(history[0].gpu_ms + history[2].gpu_ms, 0.0f, 0.0f);
  // Frames without a time do not pull the average down.
  EXPECT_NEAR(profiler.Summarize(10.0f).average.gpu_ms, 3.0f, 1e-5f);
}

WIESEL_TEST(ProfilerSurvivesScriptsThatForgetToEnd) {
  EngineProfiler engine;
  FrameProfiler& profiler = engine.profiler;
  {
    ProfileScope update("Update");
    {
      ProfileScope script("Boss");
      profiler.Begin("Think");
      profiler.Begin("Path");
      // no End
    }
    EXPECT_TRUE(profiler.open_zones() == 1);
    {
      ProfileScope script("Boss");
      profiler.Begin("Think");
      profiler.EndInner();
      profiler.EndInner();  // one too many does not end the engine's zones
      profiler.EndInner();
      EXPECT_TRUE(profiler.open_zones() == 2);
    }
    EXPECT_TRUE(profiler.open_zones() == 1);
  }
  EXPECT_TRUE(profiler.open_zones() == 0);
  profiler.NextFrame();
  const FrameProfiler::ZoneId boss = Find(profiler, "Boss");
  EXPECT_TRUE(profiler.history().back().zones[boss].calls == 2);
}

WIESEL_TEST(ProfilerForgetsWhatIsOldAndHasRoomForSoManyNames) {
  FrameProfiler profiler;
  profiler.SetEnabled(true);
  profiler.NextFrame();
  for (size_t i = 0; i < FrameProfiler::kMaxZones + 50; i++) {
    profiler.Begin("Foe " + std::to_string(i));
    profiler.Begin("Inside");
    profiler.End(0);
  }
  EXPECT_TRUE(profiler.zones().size() == FrameProfiler::kMaxZones);
  for (size_t i = 0; i < FrameProfiler::kMaxFrames + 50; i++) {
    profiler.NextFrame();
  }
  EXPECT_TRUE(profiler.history().size() == FrameProfiler::kMaxFrames);
  const uint64_t last = profiler.history().back().id;
  EXPECT_TRUE(last - profiler.history().front().id + 1 ==
              FrameProfiler::kMaxFrames);
  EXPECT_TRUE(last + 1 == profiler.frame_id());

  // Off and on again starts anew.
  profiler.SetEnabled(false);
  profiler.NextFrame();
  profiler.SetEnabled(true);
  profiler.NextFrame();
  EXPECT_TRUE(profiler.history().empty());
}

WIESEL_TEST(ProfilerReportNamesTheSlowestFrame) {
  FrameProfiler profiler;
  EXPECT_TRUE(profiler.Report().starts_with("Nothing"));
  profiler.SetEnabled(true);
  profiler.NextFrame();
  for (int i = 0; i < 6; i++) {
    profiler.Begin("Update");
    if (i == 3) {
      profiler.Begin("Loading");
      Work(20);
      profiler.End(1);
    }
    profiler.End(0);
    profiler.NextFrame();
  }
  const std::string report = profiler.Report();
  EXPECT_TRUE(report.contains("AVERAGE FRAME"));
  EXPECT_TRUE(report.find("FRAME 3,") < report.find("FRAME 0,"));
  EXPECT_TRUE(report.contains("  Loading"));
  EXPECT_TRUE(profiler.FindSlowest(10.0f) == &profiler.history()[3]);
}
