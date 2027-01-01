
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

#include <utility>

#include "events/w_events.h"
#include "util/w_logger.h"
#include "util/w_utils.h"
#include "w_pch.h"

namespace wiesel {
using WindowEventFn = std::function<void(Event&)>;

struct WindowSize {
  int32_t width;
  int32_t height;
};

// Pixels at each side of something.
struct Insets {
  float left = 0.0f;
  float top = 0.0f;
  float right = 0.0f;
  float bottom = 0.0f;
};

enum CursorMode : uint8_t {
  CursorModeNormal = 0,    // Cursor visible, absolute position
  CursorModeHidden = 1,    // Cursor hidden but constrained, absolute position
  CursorModeRelative = 2,  // Cursor hidden and unlocked, sends delta
  CursorModeUnlocked = 3   // Cursor hidden and unlocked, absolute position
};

// Identifies who requested cursor capture, so the event loop can decide
// whether to block editor UI (ImGui) events.
enum class CursorCaptureSource : uint8_t {
  None = 0,    // No capture active
  Editor = 1,  // Editor viewport right-click look
  Game = 2,    // Game script via Input.SetCursorMode
};

struct WindowProperties {
  std::string title;
  WindowSize size;
  bool resizable;

  WindowProperties(std::string title = "Wiesel",
                   const WindowSize& size = {1600, 900}, bool resizable = true)
      : title(std::move(title)), size(size), resizable(resizable) {}
};

class AppWindow {
 public:
  explicit AppWindow(const WindowProperties& properties);
  ~AppWindow();

  virtual void OnUpdate() = 0;
  virtual bool IsShouldClose() = 0;

  virtual void ImGuiInit();
  virtual void ImGuiNewFrame();

  void SetEventHandler(const WindowEventFn& callback);
  WIESEL_GETTER_FN WindowEventFn& GetEventHandler();

  virtual void SetTitle(const std::string& title);
  virtual void SetIcon(const uint8_t* pixels, int width, int height);

  // Covers the whole screen without changing its resolution.
  virtual void SetFullscreen(bool fullscreen) {}

  virtual bool IsFullscreen() const { return false; }

  virtual bool HasTouchscreen() const { return false; }

  // Opens or closes the keyboard of a phone. Nothing happens on a desktop,
  // where typed text always arrives.
  virtual void ShowKeyboard(bool shown) {}

  // Asks the screen to show so many pictures a second, 0 for the most it can.
  // False when it goes at a rate of its own, as on a desktop.
  virtual bool SetScreenRate(float frames_per_second) { return false; }

  // What a notch, round corners or a bar of the system cover at the sides.
  Insets GetSafeInsets() const {
    return test_insets_.value_or(FindSafeInsets());
  }

  // Pretends to have others, to try a layout for phones on a desktop.
  void SetTestInsets(std::optional<Insets> insets) { test_insets_ = insets; }

  virtual void SetCursorMode(CursorMode mouse_mode);
  WIESEL_GETTER_FN virtual CursorMode GetCursorMode();

  void SetCursorCaptureSource(CursorCaptureSource source) {
    cursor_capture_source_ = source;
  }

  WIESEL_GETTER_FN CursorCaptureSource GetCursorCaptureSource() const {
    return cursor_capture_source_;
  }

  virtual void WarpCursor(double x, double y);

  // Custom cursor: set from RGBA pixel data. Pass nullptr to reset to default.
  virtual void SetCustomCursor(const uint8_t* pixels, int width, int height,
                               int hotspot_x, int hotspot_y) {}

  virtual void ResetCustomCursor() {}

  // Keyboard modifier state
  virtual bool IsShiftDown() const { return false; }

  virtual bool IsCtrlDown() const { return false; }

  virtual bool IsAltDown() const { return false; }

  // Clipboard
  virtual void SetClipboardText(const std::string& text) {}

  virtual std::string GetClipboardText() { return ""; }

  // What is printed on the key in the keyboard layout of the player. Empty for
  // a key without a name.
  virtual std::string GetKeyName(KeyCode key) { return ""; }

  // Runs the two motors of a gamepad with strengths from 0 to 1, instead of
  // what they still did. `jid` is the number its events have. They stop when
  // the time is over, the window loses the focus or the gamepad is gone.
  virtual void RumbleGamepad(int jid, float low, float high, float seconds) {}

  // Also stops Vibrate.
  virtual void StopRumble() {}

  // The same for the device the game runs on, a phone in the hands.
  virtual bool CanVibrate() const { return false; }
  virtual void Vibrate(float low, float high, float seconds) {}

  virtual void GetCursorDelta(double& dx, double& dy) {
    dx = 0;
    dy = 0;
  }

  virtual void ResetCursorDelta() {}

  virtual void CreateWindowSurface(VkInstance instance,
                                   VkSurfaceKHR* surface) = 0;
  virtual void GetWindowFramebufferSize(WindowSize& size) = 0;
  virtual const char** GetRequiredInstanceExtensions(
      uint32_t* extensionsCount) = 0;

 protected:
  friend class Input;

  virtual Insets FindSafeInsets() const { return {}; }

  WindowProperties properties_;
  WindowEventFn event_handler_;
  CursorMode cursor_mode_;
  CursorCaptureSource cursor_capture_source_ = CursorCaptureSource::None;
  std::optional<Insets> test_insets_;
};
}  // namespace wiesel
