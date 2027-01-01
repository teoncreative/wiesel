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

#include "w_pch.h"
//#ifdef DEBUG
//#define WIESEL_PROFILE 1
//#endif
#include "events/w_appevents.h"
#include "events/w_events.h"
#include "events/w_keyevents.h"
#include "events/w_mouseevents.h"
#include "layer/w_layer.h"
#include "layer/w_layerimgui.h"
#include "rendering/w_renderer.h"
#include "scene/w_scene.h"
#include "util/w_platform.h"
#include "util/w_utils.h"

namespace wiesel {
class Application {
 public:
  Application(const WindowProperties&& window_props,
              const RendererProperties&& renderer_props);
  virtual ~Application();

  virtual void Init() = 0;

  // Until Close is called. On iOS it returns at once, and the screen asks for
  // the frames from then on.
  void Run();
  // Ends the run after this frame, with what the program returns.
  void Close(int exit_code = 0);

  WIESEL_GETTER_FN int exit_code() const { return exit_code_; }

  void OnEvent(Event& event);

  void PushLayer(const std::shared_ptr<Layer>& layer);
  void RemoveLayer(const std::shared_ptr<Layer>& layer);

  bool OnWindowClose(WindowClosedEvent& event);
  bool OnWindowResize(WindowResizedEvent& event);
  bool OnWindowMinimized(WindowMinimizedEvent& event);
  bool OnWindowRestored(WindowRestoredEvent& event);

  WIESEL_GETTER_FN std::shared_ptr<AppWindow> GetWindow();

  WIESEL_GETTER_FN float_t GetFPS() const { return fps_; }

  WIESEL_GETTER_FN float_t GetDeltaTime() const { return delta_time_; }

  // 0 is no limit.
  void SetMaxFPS(float_t max_fps);

  WIESEL_GETTER_FN float_t GetMaxFPS() const { return max_fps_; }

  void SetIdleMaxFPS(float_t fps) { idle_max_fps_ = fps; }

  // On a phone or tablet, or pretending to be for a test.
  bool is_mobile() const { return is_mobile_; }
  void SetMobile(bool is_mobile) { is_mobile_ = is_mobile; }

  void SetIdleTimeout(float_t seconds) { idle_timeout_ = seconds; }

  // 0 lets the world stand still. The UI goes on.
  void SetTimeScale(float_t time_scale) {
    time_scale_ = std::max(time_scale, 0.0f);
  }

  WIESEL_GETTER_FN float_t GetTimeScale() const { return time_scale_; }

  // Seconds that passed in the world, at its time scale. The clock of whatever
  // moves by itself in it, such as shaders.
  WIESEL_GETTER_FN double GetWorldTime() const { return world_time_; }

  WIESEL_GETTER_FN const WindowSize& GetWindowSize();

  void SubmitToMainThread(std::function<void()> fn);
  // Runs what was submitted so far. Every frame does, and so may code on the
  // main thread that needs the result at once.
  void ExecuteQueue();

 private:
  void RunFrame();
  void UpdateKeyboardAxis();
  void EnterBackground();
  void LeaveBackground();
  // Sleeps until the next frame may start.
  void LimitFrameRate();

 protected:
  std::vector<std::function<void()>> main_thread_queue_;
  std::mutex main_thread_queue_mutex_;

  bool is_running_;
  uint64_t frames_run_ = 0;  // headless
  int exit_code_ = 0;
  bool is_minimized_;
  // Held while the program is in the background, where no thread may give the
  // graphics card anything to do.
  std::unique_lock<std::mutex> background_lock_;
  bool window_resized_;
  WindowSize window_size_;
  // proper layer stack
  std::vector<std::shared_ptr<Layer>> layers_;
  std::shared_ptr<ImGuiLayer> imgui_layer_;
  uint32_t layer_counter_;
  std::shared_ptr<AppWindow> window_;
  float_t previous_frame_ = 0.0;
  float_t delta_time_ = 0.0;

  float_t fps_timer_ = 0.0f;
  uint32_t frame_count_ = 0;
  float_t fps_ = 0.0f;
  uint64_t frame_start_ns_ = 0;
  float_t max_fps_ = 0.0f;        // 0 = unlimited
  float_t idle_max_fps_ = 15.0f;  // FPS when idle (no input)
  bool is_mobile_ = kIsPhone;
  // The screen keeps to max_fps_ itself, so frames only wait for it.
  bool screen_limits_fps_ = false;
  // Seconds of no input before idle mode. Never, unless an application asks:
  // a game goes on while the player only watches.
  float_t idle_timeout_ = std::numeric_limits<float_t>::infinity();
  float_t idle_timer_ = 0.0f;
  bool is_idle_ = false;
  bool had_input_this_frame_ = false;
  float_t time_scale_ = 1.0f;
  double world_time_ = 0.0;
};

}  // namespace wiesel
