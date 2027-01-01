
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

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include "w_pch.h"

#include "input/w_touch_mouse.h"
#include "util/w_gamepadcodes.h"
#include "window/w_window.h"

namespace wiesel {
class SdlAppWindow : public AppWindow {
 public:
  explicit SdlAppWindow(const WindowProperties&& properties);
  ~SdlAppWindow();

  void OnUpdate() override;
  bool IsShouldClose() override;

  void ImGuiInit() override;
  void ImGuiNewFrame() override;

  void CreateWindowSurface(VkInstance instance, VkSurfaceKHR* surface) override;
  void GetWindowFramebufferSize(WindowSize& size) override;
  const char** GetRequiredInstanceExtensions(
      uint32_t* extensionsCount) override;

  void SetTitle(const std::string& title) override;
  void SetIcon(const uint8_t* pixels, int width, int height) override;
  void SetFullscreen(bool fullscreen) override;
  bool IsFullscreen() const override;
  bool HasTouchscreen() const override;
  void ShowKeyboard(bool shown) override;
  bool SetScreenRate(float frames_per_second) override;
  void SetCursorMode(CursorMode cursor_mode) override;
  void WarpCursor(double x, double y) override;
  void GetCursorDelta(double& dx, double& dy) override;
  void ResetCursorDelta() override;

  bool IsShiftDown() const override;
  bool IsCtrlDown() const override;
  bool IsAltDown() const override;
  void SetClipboardText(const std::string& text) override;
  std::string GetClipboardText() override;
  std::string GetKeyName(KeyCode key) override;
  void RumbleGamepad(int jid, float low, float high, float seconds) override;
  void StopRumble() override;
  bool CanVibrate() const override;
  void Vibrate(float low, float high, float seconds) override;

  void SetCustomCursor(const uint8_t* pixels, int width, int height,
                       int hotspot_x, int hotspot_y) override;
  void ResetCustomCursor() override;

 protected:
  Insets FindSafeInsets() const override;

 private:
  void HandleEvent(const SDL_Event& event);
  void HandleFinger(const SDL_TouchFingerEvent& finger, TouchPhase phase);
  // Hears of the background at once, a phone does not wait for the next poll.
  static bool WatchEvents(void* self, SDL_Event* event);
  void TrackBackground(uint32_t event_type);

  static KeyCode TranslateKeyCode(SDL_Scancode scancode);
  // Negative for a button that has no code.
  static GamepadButton TranslateGamepadButton(uint8_t sdl_button);

  WindowSize window_size_;
  WindowSize framebuffer_size_;
  // Framebuffer pixels per window unit, fractional on scaled displays.
  glm::vec2 scale_ = {1.0f, 1.0f};

  SDL_Window* handle_{};
  SDL_Cursor* custom_cursor_ = nullptr;
  bool should_close_ = false;
  double prev_cursor_x_ = 0.0, prev_cursor_y_ = 0.0;
  bool cursor_relative_first_ = true;
  double cursor_delta_x_ = 0.0, cursor_delta_y_ = 0.0;

  // The movement of the mouse in this frame, in window units.
  bool mouse_moved_ = false;
  glm::dvec2 mouse_way_ = {0.0, 0.0};
  SDL_MouseMotionEvent last_motion_{};

  std::map<std::pair<SDL_TouchID, SDL_FingerID>, int> fingers_;
  int last_finger_ = 0;
  TouchMouse touch_mouse_;

  // Gamepad state tracking
  struct GamepadState {
    SDL_Gamepad* gamepad = nullptr;
    std::array<bool, SDL_GAMEPAD_BUTTON_COUNT> buttons{};
    std::array<float, SDL_GAMEPAD_AXIS_COUNT> axes{};
  };

  std::unordered_map<SDL_JoystickID, GamepadState> gamepads_;
  bool focused_ = false;
  bool in_background_ = false;
};
}  // namespace wiesel