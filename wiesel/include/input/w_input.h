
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

#include "events/w_appevents.h"
#include "events/w_events.h"
#include "events/w_keyevents.h"
#include "events/w_mouseevents.h"
#include "events/w_touchevents.h"
#include "util/w_gamepadcodes.h"
#include "util/w_keycodes.h"
#include "util/w_mousecodes.h"

namespace wiesel {
class MouseMovedEvent;

// A key or button. It may go down and up within one frame, which counts as
// held, pressed and released in that frame.
class KeyData {
 public:
  void Press() {
    went_down_ = went_down_ || !down_;
    down_ = true;
  }

  void Release() {
    went_up_ = went_up_ || down_;
    down_ = false;
  }

  // Call before the events of a frame.
  void NextFrame() {
    went_down_ = false;
    went_up_ = false;
  }

  bool IsHeld() const { return down_ || went_down_; }
  bool WasPressed() const { return went_down_; }
  bool WasReleased() const { return went_up_; }
  // Let go and then pressed again, both in this frame.
  bool WasPressedAgain() const { return went_up_ && went_down_ && down_; }

 private:
  bool down_ = false;
  bool went_down_ = false;
  bool went_up_ = false;
};

// A finger on the screen.
struct Touch {
  int id = 0;  // see TouchEvent::finger
  glm::vec2 position = {0.0f, 0.0f};
  KeyData state;
};

enum InputMode { kInputModeKeyboardAndMouse, kInputModeGamepad };

struct InputSettings;
struct InputContext;
struct InputAction;
struct InputAxisMapping;

// Max players supported
constexpr int kMaxPlayers = 4;

// Per-gamepad state
struct GamepadState {
  bool connected = false;
  int jid = -1;  // of the window's events, grows with every connection
  std::string name;
  KeyData buttons[GamepadButtonCount] = {};
  float axes[GamepadAxisCount] = {};
};

// Per-player assignment
struct PlayerSlot {
  bool active = false;
  std::string context_name;  // which InputContext this player uses
  int gamepad_index = -1;    // index into gamepads_ array (-1 = keyboard/mouse)

  // Smoothed axis values for digital inputs (keyboard)
  std::unordered_map<std::string, float> smoothed_axes;

  InputMode GetInputMode() const {
    return gamepad_index >= 0 ? kInputModeGamepad : kInputModeKeyboardAndMouse;
  }
};

constexpr int kMaxMouseButtons = 8;
constexpr int kMaxGamepads = 16;

class InputManager {
 public:
  InputManager();

  // --- Single-player convenience (player 0) ---
  bool GetAction(const std::string& action);
  bool GetActionDown(const std::string& action);
  bool GetActionUp(const std::string& action);
  float GetAxis(const std::string& axis_name);

  // --- Multi-player ---
  bool GetAction(int player, const std::string& action);
  bool GetActionDown(int player, const std::string& action);
  bool GetActionUp(int player, const std::string& action);
  float GetAxis(int player, const std::string& axis_name);

  // --- Player management ---
  void AssignPlayer(int player, const std::string& context,
                    int gamepad_index = -1);
  void UnassignPlayer(int player);
  const PlayerSlot& GetPlayerSlot(int player);

  // --- Raw key queries (not context-aware) ---
  // Knows a key as well when a layer or script handled its event.
  bool IsKeyPressed(KeyCode code);
  bool IsGamepadButtonPressed(int gamepad_index, GamepadButton button);
  float GetGamepadAxis(int gamepad_index, GamepadAxis axis);

  // --- Mouse ---
  int GetMouseX();
  int GetMouseY();
  bool IsMouseButtonPressed(MouseCode button);
  bool IsMouseButtonDown(MouseCode button);
  bool IsMouseButtonUp(MouseCode button);
  bool WasMouseButtonPressedAgain(MouseCode button);
  // False after a finger that was the mouse is gone. Nothing is hovered then.
  bool HasPointer() const;

  // --- Touchscreen ---
  // The fingers that are down, oldest first. One that comes and goes within a
  // frame is there for that frame.
  WIESEL_GETTER_FN const std::vector<Touch>& touches() const {
    return touches_;
  }

  // --- Gamepad info ---
  // A gamepad gets the first free slot and keeps it until it is unplugged, so
  // there may be empty ones before it.
  int GetConnectedGamepadCount();
  const GamepadState& GetGamepadState(int index);

  // --- Input mode (per-player, derived from device assignment) ---
  InputMode GetInputMode(int player = 0);

  // --- System ---
  void Update();
  // Every event, before anybody can handle it.
  void Track(Event& event);
  // What nobody handled.
  void OnEvent(Event& event);
  void LoadFromSettings(const InputSettings& settings);

  // While something over the game has the keyboard and the mouse. Everything
  // that is held counts as let go, and nothing goes down until it is over.
  void SetCaptured(bool captured);

  void SetEnabled(bool enabled);
  bool IsEnabled();

 private:
  // --- Helpers ---
  const InputContext* GetContext(const std::string& name);
  const InputContext* GetPlayerContext(int player);
  const InputAction* FindAction(const InputContext* ctx,
                                const std::string& name);
  const InputAxisMapping* FindAxis(const InputContext* ctx,
                                   const std::string& name);
  bool IsActionActive(const PlayerSlot& slot, const InputAction* action,
                      const std::function<bool(KeyCode)>& check_key,
                      const std::function<bool(int, GamepadButton)>& check_btn);

  // --- Raw key checks ---
  bool RawKeyPressed(KeyCode code);
  bool RawKeyDown(KeyCode code);
  bool RawKeyUp(KeyCode code);
  bool RawBtnPressed(int gp, GamepadButton btn);
  bool RawBtnDown(int gp, GamepadButton btn);
  bool RawBtnUp(int gp, GamepadButton btn);

  // Null when it has no slot.
  GamepadState* FindGamepad(int jid);
  // One that was never touched for a slot or button that does not exist.
  const KeyData& GetGamepadButton(int slot, GamepadButton button) const;

  // --- Event handlers ---
  bool OnKeyPressed(KeyPressedEvent& event);
  bool OnKeyReleased(KeyReleasedEvent& event);
  bool OnMouseMoved(MouseMovedEvent& event);
  bool OnMouseButtonPressed(MouseButtonPressedEvent& event);
  bool OnMouseButtonReleased(MouseButtonReleasedEvent& event);
  bool OnTouch(TouchEvent& event);
  bool OnJoystickConnect(JoystickConnectedEvent& event);
  bool OnJoystickDisconnect(JoystickDisconnectedEvent& event);
  bool OnJoystickButtonPressed(JoystickButtonPressedEvent& event);
  bool OnJoystickButtonReleased(JoystickButtonReleasedEvent& event);
  bool OnJoystickAxisMoved(JoystickAxisMovedEvent& event);

  // --- Data ---
  std::map<KeyCode, KeyData> keys_;
  std::map<KeyCode, KeyData> raw_keys_;  // see Track
  bool captured_ = false;
  int mouse_x_ = 0;
  int mouse_y_ = 0;
  bool mouse_is_finger_ = false;
  KeyData mouse_buttons_[kMaxMouseButtons] = {};
  std::vector<Touch> touches_;
  float mouse_axis_x_ = 0.0f;
  float mouse_axis_y_ = 0.0f;
  float mouse_axis_sens_x_ = 80.0f;
  float mouse_axis_sens_y_ = 80.0f;
  GamepadState gamepads_[kMaxGamepads] = {};
  PlayerSlot players_[kMaxPlayers] = {};
  std::map<std::string, InputContext> contexts_;
  bool input_enabled_ = true;
};

}  // namespace wiesel