
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "window/w_sdlwindow.h"

#include <backends/imgui_impl_sdl3.h>
#include <imgui.h>

#include "events/w_appevents.h"
#include "events/w_keyevents.h"
#include "events/w_mouseevents.h"
#include "util/w_keycodes.h"
#include "util/w_platform.h"
#include "w_engine.h"

namespace wiesel {

#ifdef SDL_PLATFORM_IOS
void SetScreenRateIos(float frames_per_second);
bool CanVibrateIos();
void VibrateIos(float low, float high, float seconds);
#endif

// SDL counts from one and has the middle button before the right one.
static MouseCode ToMouseCode(uint8_t sdl_button) {
  switch (sdl_button) {
    case SDL_BUTTON_MIDDLE:
      return kMouseButtonMiddle;
    case SDL_BUTTON_RIGHT:
      return kMouseButtonRight;
    default:
      return static_cast<MouseCode>(sdl_button - 1);
  }
}

// Map SDL3 scancodes to engine KeyCode
KeyCode SdlAppWindow::TranslateKeyCode(SDL_Scancode scancode) {
  // clang-format off
  switch (scancode) {
    case SDL_SCANCODE_SPACE:         return KeySpace;
    case SDL_SCANCODE_APOSTROPHE:    return KeyApostrophe;
    case SDL_SCANCODE_COMMA:         return KeyComma;
    case SDL_SCANCODE_MINUS:         return KeyMinus;
    case SDL_SCANCODE_PERIOD:        return KeyPeriod;
    case SDL_SCANCODE_SLASH:         return KeySlash;
    case SDL_SCANCODE_0:             return Key0;
    case SDL_SCANCODE_1:             return Key1;
    case SDL_SCANCODE_2:             return Key2;
    case SDL_SCANCODE_3:             return Key3;
    case SDL_SCANCODE_4:             return Key4;
    case SDL_SCANCODE_5:             return Key5;
    case SDL_SCANCODE_6:             return Key6;
    case SDL_SCANCODE_7:             return Key7;
    case SDL_SCANCODE_8:             return Key8;
    case SDL_SCANCODE_9:             return Key9;
    case SDL_SCANCODE_SEMICOLON:     return KeySemicolon;
    case SDL_SCANCODE_EQUALS:        return KeyEqual;
    case SDL_SCANCODE_A:             return KeyA;
    case SDL_SCANCODE_B:             return KeyB;
    case SDL_SCANCODE_C:             return KeyC;
    case SDL_SCANCODE_D:             return KeyD;
    case SDL_SCANCODE_E:             return KeyE;
    case SDL_SCANCODE_F:             return KeyF;
    case SDL_SCANCODE_G:             return KeyG;
    case SDL_SCANCODE_H:             return KeyH;
    case SDL_SCANCODE_I:             return KeyI;
    case SDL_SCANCODE_J:             return KeyJ;
    case SDL_SCANCODE_K:             return KeyK;
    case SDL_SCANCODE_L:             return KeyL;
    case SDL_SCANCODE_M:             return KeyM;
    case SDL_SCANCODE_N:             return KeyN;
    case SDL_SCANCODE_O:             return KeyO;
    case SDL_SCANCODE_P:             return KeyP;
    case SDL_SCANCODE_Q:             return KeyQ;
    case SDL_SCANCODE_R:             return KeyR;
    case SDL_SCANCODE_S:             return KeyS;
    case SDL_SCANCODE_T:             return KeyT;
    case SDL_SCANCODE_U:             return KeyU;
    case SDL_SCANCODE_V:             return KeyV;
    case SDL_SCANCODE_W:             return KeyW;
    case SDL_SCANCODE_X:             return KeyX;
    case SDL_SCANCODE_Y:             return KeyY;
    case SDL_SCANCODE_Z:             return KeyZ;
    case SDL_SCANCODE_LEFTBRACKET:   return KeyLeftBracket;
    case SDL_SCANCODE_BACKSLASH:     return KeyBackslash;
    case SDL_SCANCODE_NONUSHASH:     return KeyWorld1;
    // Next to the left shift on keyboards with one key more, such as Turkish
    case SDL_SCANCODE_NONUSBACKSLASH: return KeyWorld2;
    case SDL_SCANCODE_RIGHTBRACKET:  return KeyRightBracket;
    case SDL_SCANCODE_GRAVE:         return KeyGraveAccent;
    case SDL_SCANCODE_ESCAPE:        return KeyEscape;
    case SDL_SCANCODE_RETURN:        return KeyEnter;
    case SDL_SCANCODE_TAB:           return KeyTab;
    case SDL_SCANCODE_BACKSPACE:     return KeyBackspace;
    case SDL_SCANCODE_INSERT:        return KeyInsert;
    case SDL_SCANCODE_DELETE:        return KeyDelete;
    case SDL_SCANCODE_RIGHT:         return KeyArrowRight;
    case SDL_SCANCODE_LEFT:          return KeyArrowLeft;
    case SDL_SCANCODE_DOWN:          return KeyArrowDown;
    case SDL_SCANCODE_UP:            return KeyArrowUp;
    case SDL_SCANCODE_PAGEUP:        return KeyPageUp;
    case SDL_SCANCODE_PAGEDOWN:      return KeyPageDown;
    case SDL_SCANCODE_HOME:          return KeyHome;
    case SDL_SCANCODE_END:           return KeyEnd;
    case SDL_SCANCODE_CAPSLOCK:      return KeyCapsLock;
    case SDL_SCANCODE_SCROLLLOCK:    return KeyScrollLock;
    case SDL_SCANCODE_NUMLOCKCLEAR:  return KeyNumLock;
    case SDL_SCANCODE_PRINTSCREEN:   return KeyPrintScreen;
    case SDL_SCANCODE_PAUSE:         return KeyPause;
    case SDL_SCANCODE_F1:            return KeyF1;
    case SDL_SCANCODE_F2:            return KeyF2;
    case SDL_SCANCODE_F3:            return KeyF3;
    case SDL_SCANCODE_F4:            return KeyF4;
    case SDL_SCANCODE_F5:            return KeyF5;
    case SDL_SCANCODE_F6:            return KeyF6;
    case SDL_SCANCODE_F7:            return KeyF7;
    case SDL_SCANCODE_F8:            return KeyF8;
    case SDL_SCANCODE_F9:            return KeyF9;
    case SDL_SCANCODE_F10:           return KeyF10;
    case SDL_SCANCODE_F11:           return KeyF11;
    case SDL_SCANCODE_F12:           return KeyF12;
    case SDL_SCANCODE_F13:           return KeyF13;
    case SDL_SCANCODE_F14:           return KeyF14;
    case SDL_SCANCODE_F15:           return KeyF15;
    case SDL_SCANCODE_F16:           return KeyF16;
    case SDL_SCANCODE_F17:           return KeyF17;
    case SDL_SCANCODE_F18:           return KeyF18;
    case SDL_SCANCODE_F19:           return KeyF19;
    case SDL_SCANCODE_F20:           return KeyF20;
    case SDL_SCANCODE_F21:           return KeyF21;
    case SDL_SCANCODE_F22:           return KeyF22;
    case SDL_SCANCODE_F23:           return KeyF23;
    case SDL_SCANCODE_F24:           return KeyF24;
    case SDL_SCANCODE_KP_0:          return KeyKeypad0;
    case SDL_SCANCODE_KP_1:          return KeyKeypad1;
    case SDL_SCANCODE_KP_2:          return KeyKeypad2;
    case SDL_SCANCODE_KP_3:          return KeyKeypad3;
    case SDL_SCANCODE_KP_4:          return KeyKeypad4;
    case SDL_SCANCODE_KP_5:          return KeyKeypad5;
    case SDL_SCANCODE_KP_6:          return KeyKeypad6;
    case SDL_SCANCODE_KP_7:          return KeyKeypad7;
    case SDL_SCANCODE_KP_8:          return KeyKeypad8;
    case SDL_SCANCODE_KP_9:          return KeyKeypad9;
    case SDL_SCANCODE_KP_PERIOD:     return KeyKeypadDecimal;
    case SDL_SCANCODE_KP_DIVIDE:     return KeyKeypadDivide;
    case SDL_SCANCODE_KP_MULTIPLY:   return KeyKeypadMultiply;
    case SDL_SCANCODE_KP_MINUS:      return KeyKeypadSubtract;
    case SDL_SCANCODE_KP_PLUS:       return KeyKeypadAdd;
    case SDL_SCANCODE_KP_ENTER:      return KeyKeypadEnter;
    case SDL_SCANCODE_KP_EQUALS:     return KeyKeypadEqual;
    case SDL_SCANCODE_LSHIFT:        return KeyLeftShift;
    case SDL_SCANCODE_LCTRL:         return KeyLeftControl;
    case SDL_SCANCODE_LALT:          return KeyLeftAlt;
    case SDL_SCANCODE_LGUI:          return KeyLeftSuper;
    case SDL_SCANCODE_RSHIFT:        return KeyRightShift;
    case SDL_SCANCODE_RCTRL:         return KeyRightControl;
    case SDL_SCANCODE_RALT:          return KeyRightAlt;
    case SDL_SCANCODE_RGUI:          return KeyRightSuper;
    case SDL_SCANCODE_MENU:          return KeyMenu;
    default:                         return KeyUnknown;
  }
  // clang-format on
}

GamepadButton SdlAppWindow::TranslateGamepadButton(uint8_t sdl_button) {
  // clang-format off
  switch (sdl_button) {
    case SDL_GAMEPAD_BUTTON_SOUTH:          return GamepadButtonA;
    case SDL_GAMEPAD_BUTTON_EAST:           return GamepadButtonB;
    case SDL_GAMEPAD_BUTTON_WEST:           return GamepadButtonX;
    case SDL_GAMEPAD_BUTTON_NORTH:          return GamepadButtonY;
    case SDL_GAMEPAD_BUTTON_LEFT_SHOULDER:  return GamepadButtonLB;
    case SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER: return GamepadButtonRB;
    case SDL_GAMEPAD_BUTTON_BACK:           return GamepadButtonBack;
    case SDL_GAMEPAD_BUTTON_START:          return GamepadButtonStart;
    case SDL_GAMEPAD_BUTTON_GUIDE:          return GamepadButtonGuide;
    case SDL_GAMEPAD_BUTTON_LEFT_STICK:     return GamepadButtonLeftStick;
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK:    return GamepadButtonRightStick;
    case SDL_GAMEPAD_BUTTON_DPAD_UP:        return GamepadButtonDPadUp;
    case SDL_GAMEPAD_BUTTON_DPAD_RIGHT:     return GamepadButtonDPadRight;
    case SDL_GAMEPAD_BUTTON_DPAD_DOWN:      return GamepadButtonDPadDown;
    case SDL_GAMEPAD_BUTTON_DPAD_LEFT:      return GamepadButtonDPadLeft;
    default:                                return -1;
  }
  // clang-format on
}

SdlAppWindow::SdlAppWindow(const WindowProperties&& properties)
    : AppWindow(properties) {
  // SDL would only ever let the first finger be the mouse, see TouchMouse.
  SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
  // The gestures of the system at the edges only count at the second try.
  // Otherwise it holds back every touch there until it knows.
  SDL_SetHint(SDL_HINT_IOS_HIDE_HOME_INDICATOR, "2");
  SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD);
  LOG_DEBUG("SDL3 Vulkan Support: {}", SDL_Vulkan_LoadLibrary(nullptr));

  SDL_WindowFlags flags = SDL_WINDOW_VULKAN;
  if (kIsPhone) {
    // Without the bar with the clock, and in all pixels it has
    flags |= SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIGH_PIXEL_DENSITY;
  }
  if (properties_.resizable) {
    flags |= SDL_WINDOW_RESIZABLE;
  }

  handle_ = SDL_CreateWindow(properties_.title.c_str(), properties_.size.width,
                             properties_.size.height, flags);

  int w, h;
  SDL_GetWindowSizeInPixels(handle_, &w, &h);
  framebuffer_size_ = {w, h};
  SDL_GetWindowSize(handle_, &w, &h);
  window_size_ = {w, h};
  scale_.x = framebuffer_size_.width / static_cast<float>(window_size_.width);
  scale_.y = framebuffer_size_.height / static_cast<float>(window_size_.height);

  // Typed text comes only after this, which opens the keyboard of a phone.
  if (!kIsPhone) {
    SDL_StartTextInput(handle_);
  }
  SDL_AddEventWatch(WatchEvents, this);
}

SdlAppWindow::~SdlAppWindow() {
  LOG_DEBUG("Destroying SdlAppWindow");
  SDL_RemoveEventWatch(WatchEvents, this);
  for (auto& [id, state] : gamepads_) {
    if (state.gamepad) {
      SDL_CloseGamepad(state.gamepad);
    }
  }
  SDL_DestroyWindow(handle_);
  SDL_Quit();
}

void SdlAppWindow::OnUpdate() {
  PROFILE_ZONE_SCOPED();

  mouse_moved_ = false;
  mouse_way_ = {0.0, 0.0};
  {
    PROFILE_ZONE_SCOPED_N("SDL_PollEvent");
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
      HandleEvent(event);
    }
  }

  // One event for all the ways it went in this frame.
  if (mouse_moved_) {
    const bool is_relative = cursor_mode_ == CursorModeRelative;
    const glm::dvec2 scale = is_relative ? glm::dvec2(1.0) : glm::dvec2(scale_);
    MouseMovedEvent event(last_motion_.x * scale.x, last_motion_.y * scale.y,
                          mouse_way_.x / window_size_.width,
                          mouse_way_.y / window_size_.width, cursor_mode_,
                          last_motion_.which == SDL_TOUCH_MOUSEID);
    GetEventHandler()(event);
  }
}

void SdlAppWindow::HandleEvent(const SDL_Event& e) {
  if (ImGui::GetCurrentContext() &&
      cursor_capture_source_ != CursorCaptureSource::Game) {
    ImGui_ImplSDL3_ProcessEvent(&e);
  }
  TrackBackground(e.type);

  switch (e.type) {
    case SDL_EVENT_QUIT: {
      WindowClosedEvent event;
      GetEventHandler()(event);
      break;
    }

    case SDL_EVENT_WINDOW_MINIMIZED: {
      WindowMinimizedEvent event{};
      GetEventHandler()(event);
      break;
    }

    case SDL_EVENT_WINDOW_RESTORED: {
      WindowRestoredEvent event{};
      GetEventHandler()(event);
      break;
    }

    case SDL_EVENT_WINDOW_RESIZED: {
      int w, h;
      SDL_GetWindowSizeInPixels(handle_, &w, &h);
      framebuffer_size_ = {w, h};
      SDL_GetWindowSize(handle_, &w, &h);
      window_size_ = {w, h};
      scale_.x =
          framebuffer_size_.width / static_cast<float>(window_size_.width);
      scale_.y = framebuffer_size_.height /
                 static_cast<float>(window_size_.height);

      WindowResizedEvent event({w, h}, w / static_cast<float>(h));
      GetEventHandler()(event);
      break;
    }

    case SDL_EVENT_WINDOW_CLOSE_REQUESTED: {
      WindowClosedEvent event;
      GetEventHandler()(event);
      break;
    }

    case SDL_EVENT_KEY_DOWN: {
      KeyCode key = TranslateKeyCode(e.key.scancode);
      if (key != KeyUnknown) {
        KeyPressedEvent event(key, e.key.repeat);
        GetEventHandler()(event);
      }
      break;
    }

    case SDL_EVENT_KEY_UP: {
      KeyCode key = TranslateKeyCode(e.key.scancode);
      if (key != KeyUnknown) {
        KeyReleasedEvent event(key);
        GetEventHandler()(event);
      }
      break;
    }

    case SDL_EVENT_TEXT_INPUT: {
      const char* text = e.text.text;
      if (text && text[0]) {
        TextTypedEvent event(text);
        GetEventHandler()(event);
      }
      break;
    }

    case SDL_EVENT_MOUSE_BUTTON_DOWN: {
      MouseButtonPressedEvent event(ToMouseCode(e.button.button));
      GetEventHandler()(event);
      break;
    }

    case SDL_EVENT_MOUSE_BUTTON_UP: {
      MouseButtonReleasedEvent event(ToMouseCode(e.button.button));
      GetEventHandler()(event);
      break;
    }

    case SDL_EVENT_MOUSE_MOTION: {
      mouse_way_ += glm::dvec2(e.motion.xrel, e.motion.yrel);
      last_motion_ = e.motion;
      mouse_moved_ = true;
      break;
    }

    case SDL_EVENT_FINGER_DOWN: {
      if (Engine::properties().is_test_app) {
        LOG_INFO("Finger down, {:.0f} ms ago",
                 static_cast<double>(SDL_GetTicksNS() - e.tfinger.timestamp) /
                     SDL_NS_PER_MS);
      }
      HandleFinger(e.tfinger, TouchPhase::kDown);
      break;
    }

    case SDL_EVENT_FINGER_MOTION: {
      HandleFinger(e.tfinger, TouchPhase::kMoved);
      break;
    }

    case SDL_EVENT_FINGER_UP: {
      HandleFinger(e.tfinger, TouchPhase::kUp);
      break;
    }

    case SDL_EVENT_FINGER_CANCELED: {
      HandleFinger(e.tfinger, TouchPhase::kCancelled);
      break;
    }

    case SDL_EVENT_MOUSE_WHEEL: {
      MouseScrolledEvent event(e.wheel.x, e.wheel.y);
      GetEventHandler()(event);
      break;
    }

    case SDL_EVENT_DROP_FILE: {
      if (e.drop.data != nullptr) {
        const std::string_view path = e.drop.data;
        FileDroppedEvent event(std::u8string(path.begin(), path.end()),
                               glm::vec2(e.drop.x, e.drop.y) * scale_);
        GetEventHandler()(event);
      }
      break;
    }

    case SDL_EVENT_GAMEPAD_ADDED: {
      SDL_JoystickID jid = e.gdevice.which;
      SDL_Gamepad* gp = SDL_OpenGamepad(jid);
      if (gp) {
        gamepads_[jid].gamepad = gp;
        const char* name = SDL_GetGamepadName(gp);
        JoystickConnectedEvent event(jid, name ? name : "Gamepad", true);
        GetEventHandler()(event);
      }
      break;
    }

    case SDL_EVENT_GAMEPAD_REMOVED: {
      SDL_JoystickID jid = e.gdevice.which;
      auto it = gamepads_.find(jid);
      if (it != gamepads_.end()) {
        SDL_CloseGamepad(it->second.gamepad);
        gamepads_.erase(it);
      }
      JoystickDisconnectedEvent event(jid);
      GetEventHandler()(event);
      break;
    }

    case SDL_EVENT_GAMEPAD_BUTTON_DOWN: {
      JoystickButtonPressedEvent event(
          e.gbutton.which, TranslateGamepadButton(e.gbutton.button));
      GetEventHandler()(event);
      break;
    }

    case SDL_EVENT_GAMEPAD_BUTTON_UP: {
      JoystickButtonReleasedEvent event(
          e.gbutton.which, TranslateGamepadButton(e.gbutton.button));
      GetEventHandler()(event);
      break;
    }

    case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
      float value = e.gaxis.value / 32767.0f;
      float adjusted = (fabsf(value) < 0.15f) ? 0.0f : value;
      JoystickAxisMovedEvent event(e.gaxis.which, e.gaxis.axis, adjusted);
      GetEventHandler()(event);
      break;
    }

    case SDL_EVENT_WINDOW_FOCUS_GAINED: {
      focused_ = true;
      WindowFocusGainedEvent event;
      GetEventHandler()(event);
      break;
    }

    case SDL_EVENT_WINDOW_FOCUS_LOST: {
      focused_ = false;
      StopRumble();
      WindowFocusLostEvent event;
      GetEventHandler()(event);
      break;
    }

    default:
      break;
  }
}

void SdlAppWindow::HandleFinger(const SDL_TouchFingerEvent& finger,
                                TouchPhase phase) {
  // A touchpad has fingers too, and moves the mouse by itself.
  if (SDL_GetTouchDeviceType(finger.touchID) != SDL_TOUCH_DEVICE_DIRECT) {
    return;
  }
  const std::pair key(finger.touchID, finger.fingerID);
  if (phase == TouchPhase::kDown) {
    fingers_[key] = ++last_finger_;
  }
  auto found = fingers_.find(key);
  if (found == fingers_.end()) {
    return;
  }
  const int id = found->second;
  if (phase == TouchPhase::kUp || phase == TouchPhase::kCancelled) {
    fingers_.erase(found);
  }

  const glm::vec2 share(finger.x, finger.y);
  TouchEvent event(
      id, phase,
      share * glm::vec2(framebuffer_size_.width, framebuffer_size_.height));
  GetEventHandler()(event);

  // A mouse or pen that also counts as a finger is a mouse already.
  if (finger.touchID == SDL_MOUSE_TOUCHID ||
      finger.touchID == SDL_PEN_TOUCHID) {
    return;
  }
  const glm::vec2 position =
      share * glm::vec2(window_size_.width, window_size_.height);
  for (const TouchMouse::Step& step :
       touch_mouse_.OnTouch(id, phase, position)) {
    SDL_Event mouse{};
    if (step.kind == TouchMouse::Step::Kind::kMove) {
      mouse.type = SDL_EVENT_MOUSE_MOTION;
      mouse.motion.windowID = SDL_GetWindowID(handle_);
      mouse.motion.which = SDL_TOUCH_MOUSEID;
      mouse.motion.x = step.position.x;
      mouse.motion.y = step.position.y;
      mouse.motion.xrel = step.position.x - last_motion_.x;
      mouse.motion.yrel = step.position.y - last_motion_.y;
    } else {
      const bool down = step.kind == TouchMouse::Step::Kind::kPress;
      mouse.type =
          down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
      mouse.button.windowID = SDL_GetWindowID(handle_);
      mouse.button.which = SDL_TOUCH_MOUSEID;
      mouse.button.button = SDL_BUTTON_LEFT;
      mouse.button.down = down;
      mouse.button.clicks = 1;
      mouse.button.x = step.position.x;
      mouse.button.y = step.position.y;
    }
    HandleEvent(mouse);
  }
}

bool SdlAppWindow::WatchEvents(void* self, SDL_Event* event) {
  // From another thread it has to wait for the poll, scripts hear of it.
  if (SDL_IsMainThread()) {
    static_cast<SdlAppWindow*>(self)->TrackBackground(event->type);
  }
  return true;
}

void SdlAppWindow::TrackBackground(uint32_t event_type) {
  const bool entered = event_type == SDL_EVENT_WILL_ENTER_BACKGROUND;
  if ((entered || event_type == SDL_EVENT_DID_ENTER_FOREGROUND) &&
      entered != in_background_) {
    in_background_ = entered;
    BackgroundEvent event(entered);
    GetEventHandler()(event);
  }
}

bool SdlAppWindow::IsShouldClose() {
  return should_close_;
}

void SdlAppWindow::CreateWindowSurface(VkInstance instance,
                                       VkSurfaceKHR* surface) {
  if (!SDL_Vulkan_CreateSurface(handle_, instance, nullptr, surface)) {
    LOG_ERROR("Failed to create Vulkan surface: {}", SDL_GetError());
  }
}

void SdlAppWindow::GetWindowFramebufferSize(WindowSize& size) {
  int w, h;
  SDL_GetWindowSizeInPixels(handle_, &w, &h);
  size = {w, h};
}

bool SdlAppWindow::SetScreenRate(float frames_per_second) {
#ifdef SDL_PLATFORM_IOS
  SetScreenRateIos(frames_per_second);
  return true;
#else
  return false;
#endif
}

void SdlAppWindow::ShowKeyboard(bool shown) {
  if (!kIsPhone) {
    return;
  }
  if (shown) {
    SDL_StartTextInput(handle_);
  } else {
    SDL_StopTextInput(handle_);
  }
}

bool SdlAppWindow::HasTouchscreen() const {
  int count = 0;
  SDL_TouchID* devices = SDL_GetTouchDevices(&count);
  const bool found =
      std::any_of(devices, devices + count, [](SDL_TouchID device) {
        return device != SDL_PEN_TOUCHID &&
               SDL_GetTouchDeviceType(device) == SDL_TOUCH_DEVICE_DIRECT;
      });
  SDL_free(devices);
  return found;
}

Insets SdlAppWindow::FindSafeInsets() const {
  SDL_Rect safe;
  if (!SDL_GetWindowSafeArea(handle_, &safe)) {
    return {};
  }
  return {.left = safe.x * scale_.x,
          .top = safe.y * scale_.y,
          .right = (window_size_.width - safe.x - safe.w) * scale_.x,
          .bottom = (window_size_.height - safe.y - safe.h) * scale_.y};
}

void SdlAppWindow::SetTitle(const std::string& title) {
  AppWindow::SetTitle(title);
  SDL_SetWindowTitle(handle_, title.c_str());
}

void SdlAppWindow::SetIcon(const uint8_t* pixels, int width, int height) {
  AppWindow::SetIcon(pixels, width, height);
  if (!pixels || width <= 0 || height <= 0) {
    return;
  }
  SDL_Surface* surface =
      SDL_CreateSurfaceFrom(width, height, SDL_PIXELFORMAT_RGBA32,
                            const_cast<uint8_t*>(pixels), width * 4);
  if (surface) {
    SDL_SetWindowIcon(handle_, surface);
    SDL_DestroySurface(surface);
  }
}

// TOCHECK: switching has not been seen on a real desktop.
void SdlAppWindow::SetFullscreen(bool fullscreen) {
  if (!SDL_SetWindowFullscreen(handle_, fullscreen)) {
    LOG_WARN("Could not switch fullscreen: {}", SDL_GetError());
  }
}

bool SdlAppWindow::IsFullscreen() const {
  return (SDL_GetWindowFlags(handle_) & SDL_WINDOW_FULLSCREEN) != 0;
}

void SdlAppWindow::SetCursorMode(CursorMode cursor_mode) {
  cursor_mode_ = cursor_mode;
  switch (cursor_mode) {
    case CursorModeNormal: {
      SDL_SetWindowRelativeMouseMode(handle_, false);
      SDL_ShowCursor();
      break;
    }
    case CursorModeHidden: {
      SDL_SetWindowRelativeMouseMode(handle_, false);
      SDL_HideCursor();
      break;
    }
    case CursorModeRelative: {
      cursor_relative_first_ = true;
      cursor_delta_x_ = 0.0;
      cursor_delta_y_ = 0.0;
      SDL_SetWindowRelativeMouseMode(handle_, true);
      break;
    }
    case CursorModeUnlocked: {
      cursor_relative_first_ = true;
      cursor_delta_x_ = 0.0;
      cursor_delta_y_ = 0.0;
      SDL_SetWindowRelativeMouseMode(handle_, true);
      break;
    }
  }
}

void SdlAppWindow::WarpCursor(double x, double y) {
  SDL_WarpMouseInWindow(handle_, static_cast<float>(x), static_cast<float>(y));
}

void SdlAppWindow::GetCursorDelta(double& dx, double& dy) {
  dx = cursor_delta_x_;
  dy = cursor_delta_y_;
}

void SdlAppWindow::ResetCursorDelta() {
  cursor_delta_x_ = 0.0;
  cursor_delta_y_ = 0.0;
}

bool SdlAppWindow::IsShiftDown() const {
  return (SDL_GetModState() & SDL_KMOD_SHIFT) != 0;
}

bool SdlAppWindow::IsCtrlDown() const {
  return (SDL_GetModState() & SDL_KMOD_CTRL) != 0;
}

bool SdlAppWindow::IsAltDown() const {
  return (SDL_GetModState() & SDL_KMOD_ALT) != 0;
}

void SdlAppWindow::SetClipboardText(const std::string& text) {
  SDL_SetClipboardText(text.c_str());
}

std::string SdlAppWindow::GetKeyName(KeyCode key) {
  if (key == KeyUnknown) {
    return "";
  }
  for (int i = 0; i < SDL_SCANCODE_COUNT; i++) {
    const SDL_Scancode scancode = static_cast<SDL_Scancode>(i);
    if (TranslateKeyCode(scancode) == key) {
      return SDL_GetKeyName(
          SDL_GetKeyFromScancode(scancode, SDL_KMOD_NONE, false));
    }
  }
  return "";
}

void SdlAppWindow::RumbleGamepad(int jid, float low, float high,
                                 float seconds) {
  auto it = gamepads_.find(static_cast<SDL_JoystickID>(jid));
  if (it == gamepads_.end()) {
    return;
  }
  // SDL takes no time at all for no end.
  const bool runs = focused_ && seconds > 0.0f;
  auto strength = [runs](float share) {
    return static_cast<Uint16>(
        runs ? glm::clamp(share, 0.0f, 1.0f) * SDL_MAX_UINT16 : 0.0f);
  };
  // As long as SDL lets them run at most.
  const float milliseconds = glm::clamp(seconds * 1000.0f, 1.0f, 65535.0f);
  // Fails for one without motors, which is fine.
  SDL_RumbleGamepad(it->second.gamepad, strength(low), strength(high),
                    static_cast<Uint32>(milliseconds));
}

void SdlAppWindow::StopRumble() {
  for (auto& [id, state] : gamepads_) {
    SDL_RumbleGamepad(state.gamepad, 0, 0, 0);
  }
  Vibrate(0.0f, 0.0f, 0.0f);
}

bool SdlAppWindow::CanVibrate() const {
#ifdef SDL_PLATFORM_IOS
  return CanVibrateIos();
#else
  return false;
#endif
}

void SdlAppWindow::Vibrate(float low, float high, float seconds) {
#ifdef SDL_PLATFORM_IOS
  VibrateIos(low, high, focused_ ? seconds : 0.0f);
#endif
}

std::string SdlAppWindow::GetClipboardText() {
  char* clip = SDL_GetClipboardText();
  std::string result;
  if (clip) {
    result = clip;
    SDL_free(clip);
  }
  return result;
}

void SdlAppWindow::SetCustomCursor(const uint8_t* pixels, int width, int height,
                                   int hotspot_x, int hotspot_y) {
  ResetCustomCursor();
  SDL_Surface* surface =
      SDL_CreateSurfaceFrom(width, height, SDL_PIXELFORMAT_ABGR8888,
                            const_cast<uint8_t*>(pixels), width * 4);
  if (surface) {
    custom_cursor_ = SDL_CreateColorCursor(surface, hotspot_x, hotspot_y);
    SDL_DestroySurface(surface);
    if (custom_cursor_) {
      SDL_SetCursor(custom_cursor_);
    }
  }
}

void SdlAppWindow::ResetCustomCursor() {
  if (custom_cursor_) {
    SDL_SetCursor(SDL_GetDefaultCursor());
    SDL_DestroyCursor(custom_cursor_);
    custom_cursor_ = nullptr;
  }
}

const char** SdlAppWindow::GetRequiredInstanceExtensions(
    uint32_t* extensionsCount) {
  Uint32 count = 0;
  const char* const* extensions = SDL_Vulkan_GetInstanceExtensions(&count);
  *extensionsCount = count;
  return const_cast<const char**>(extensions);
}

void SdlAppWindow::ImGuiInit() {
  ImGui_ImplSDL3_InitForVulkan(handle_);
}

void SdlAppWindow::ImGuiNewFrame() {
  ImGui_ImplSDL3_NewFrame();
}

float_t Time::GetTime() {
  return static_cast<float_t>(SDL_GetTicks()) / 1000.0;
}

}  // namespace wiesel