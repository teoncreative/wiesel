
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

#include <memory>
#include <string>

#include "debug/w_console_window.h"
#include "debug/w_profiler_view.h"
#include "layer/w_layer.h"
#include "layer/w_layerimgui.h"
#include "window/w_window.h"

namespace wiesel {

// The developer console and the profiler over a running game, as far as
// Engine::developer_tools() allows them.
//
// F7 or the key below Escape opens the console, which then has the keyboard
// and the mouse. F6 goes through the views of the profiler, and F10 writes what
// it measured to user://profiles while one is open.
//
// ImGui is only started when something is opened for the first time.
class DeveloperToolsLayer : public Layer {
 public:
  DeveloperToolsLayer() : Layer("Developer Tools Layer") {}

  void OnAttach() override;
  void OnDetach() override;
  void OnUpdate(float_t delta_time) override;
  void OnEvent(Event& event) override;
  void OnBeginPresent() override;
  void OnPresent() override;

 private:
  enum class ProfilerMode : uint8_t { kClosed, kSummary, kZones, kCount };

  bool OnKeyPressed(KeyCode key);
  void OpenConsole(bool open);
  void SetProfilerMode(ProfilerMode mode);
  void SaveProfile();
  // Takes the mouse from the game, or gives it back.
  void HoldCursor(bool hold);
  void DrawProfiler();

  std::unique_ptr<ImGuiLayer> imgui_;
  ConsoleWindow console_;
  ProfilerView profiler_view_;
  ProfilerMode profiler_mode_ = ProfilerMode::kClosed;
  bool console_open_ = false;
  // The key that opens the console also types something.
  bool ignore_text_ = false;
  bool drawing_ = false;

  bool holds_cursor_ = false;
  CursorMode game_cursor_ = CursorModeNormal;
  CursorCaptureSource game_capture_ = CursorCaptureSource::None;

  std::string message_;
  double message_until_ = 0.0;
};

}  // namespace wiesel
