//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "input/w_input.h"
#include "input/w_touch_mouse.h"

#include <SDL3/SDL.h>

#include "game/w_game_info.h"
#include "w_test.h"
#include "window/w_sdlwindow.h"

using namespace wiesel;

namespace {

constexpr MouseCode kLeft = MouseCode::kMouseButtonLeft;

void Press(InputManager& input) {
  MouseButtonPressedEvent event(kLeft);
  input.OnEvent(event);
}

void Release(InputManager& input) {
  MouseButtonReleasedEvent event(kLeft);
  input.OnEvent(event);
}

template <typename T, typename... Args>
void Send(InputManager& input, Args... args) {
  T event(args...);
  input.OnEvent(event);
}

}  // namespace

WIESEL_TEST(ButtonIsDownAndUpForOneFrameEach) {
  InputManager input;
  input.Update();
  Press(input);
  EXPECT_TRUE(input.IsMouseButtonDown(kLeft));
  EXPECT_TRUE(input.IsMouseButtonPressed(kLeft));
  EXPECT_TRUE(!input.IsMouseButtonUp(kLeft));
  input.Update();
  EXPECT_TRUE(!input.IsMouseButtonDown(kLeft));
  EXPECT_TRUE(input.IsMouseButtonPressed(kLeft));
  input.Update();
  Release(input);
  EXPECT_TRUE(input.IsMouseButtonUp(kLeft));
  EXPECT_TRUE(!input.IsMouseButtonPressed(kLeft));
  input.Update();
  EXPECT_TRUE(!input.IsMouseButtonUp(kLeft));
}

// With few frames a second a click starts and ends between two of them.
WIESEL_TEST(ClickWithinOneFrameIsNotLost) {
  InputManager input;
  input.Update();
  Press(input);
  Release(input);
  EXPECT_TRUE(input.IsMouseButtonDown(kLeft));
  EXPECT_TRUE(input.IsMouseButtonPressed(kLeft));
  EXPECT_TRUE(input.IsMouseButtonUp(kLeft));
  input.Update();
  EXPECT_TRUE(!input.IsMouseButtonDown(kLeft));
  EXPECT_TRUE(!input.IsMouseButtonPressed(kLeft));
  EXPECT_TRUE(!input.IsMouseButtonUp(kLeft));
}

WIESEL_TEST(ButtonLetGoAndPressedAgainWithinOneFrameStaysDown) {
  InputManager input;
  Press(input);
  input.Update();
  Release(input);
  Press(input);
  EXPECT_TRUE(input.IsMouseButtonUp(kLeft));
  EXPECT_TRUE(input.IsMouseButtonDown(kLeft));
  input.Update();
  EXPECT_TRUE(input.IsMouseButtonPressed(kLeft));
}

// Keyboards repeat a key that is held.
WIESEL_TEST(RepeatedPressIsNoNewPress) {
  InputManager input;
  Press(input);
  input.Update();
  Press(input);
  EXPECT_TRUE(!input.IsMouseButtonDown(kLeft));
  EXPECT_TRUE(input.IsMouseButtonPressed(kLeft));
}

// A text field that takes every key must not hide Ctrl from Ctrl+V.
WIESEL_TEST(KeyIsHeldEvenWhenItsEventWasHandled) {
  InputManager input;
  input.Update();
  KeyPressedEvent pressed(KeyLeftControl, false);
  input.Track(pressed);
  EXPECT_TRUE(input.IsKeyPressed(KeyLeftControl));
  EXPECT_TRUE(!input.IsKeyPressed(KeyRightControl));
  input.Update();
  EXPECT_TRUE(input.IsKeyPressed(KeyLeftControl));
  KeyReleasedEvent released(KeyLeftControl);
  input.Track(released);
  input.Update();
  EXPECT_TRUE(!input.IsKeyPressed(KeyLeftControl));
}

WIESEL_TEST(NoKeyIsHeldOnceTheWindowLostTheFocus) {
  InputManager input;
  KeyPressedEvent pressed(KeyLeftControl, false);
  input.Track(pressed);
  WindowFocusLostEvent lost;
  input.Track(lost);
  EXPECT_TRUE(!input.IsKeyPressed(KeyLeftControl));
}

// The window gives every connection a new number, also to the same gamepad.
WIESEL_TEST(GamepadIsTheFirstOneAgainAfterReplugging) {
  InputManager input;
  Send<JoystickConnectedEvent>(input, 7, "pad", true);
  Send<JoystickButtonPressedEvent>(input, 7, GamepadButtonLB);
  Send<JoystickAxisMovedEvent>(input, 7, GamepadAxisLeftX, 0.5f);
  EXPECT_TRUE(input.GetGamepadState(0).name == "pad");
  EXPECT_TRUE(input.IsGamepadButtonPressed(0, GamepadButtonLB));
  EXPECT_TRUE(input.GetGamepadAxis(0, GamepadAxisLeftX) == 0.5f);

  Send<JoystickDisconnectedEvent>(input, 7);
  EXPECT_TRUE(input.GetConnectedGamepadCount() == 0);
  Send<JoystickConnectedEvent>(input, 9, "pad", true);
  EXPECT_TRUE(input.GetGamepadState(0).connected);
  // nothing left of what was held when the cable came off
  EXPECT_TRUE(!input.IsGamepadButtonPressed(0, GamepadButtonLB));
  EXPECT_TRUE(input.GetGamepadAxis(0, GamepadAxisLeftX) == 0);
  Send<JoystickButtonPressedEvent>(input, 7, GamepadButtonLB);
  EXPECT_TRUE(!input.IsGamepadButtonPressed(0, GamepadButtonLB));
}

WIESEL_TEST(GamepadKeepsItsSlotWhenAnotherOneGoes) {
  InputManager input;
  Send<JoystickConnectedEvent>(input, 1, "first", true);
  Send<JoystickConnectedEvent>(input, 2, "second", true);
  Send<JoystickDisconnectedEvent>(input, 1);
  EXPECT_TRUE(!input.GetGamepadState(0).connected);
  EXPECT_TRUE(input.GetGamepadState(1).name == "second");
  for (int jid = 3; jid < 30; jid++) {
    Send<JoystickConnectedEvent>(input, jid, "more", true);
  }
  EXPECT_TRUE(input.GetConnectedGamepadCount() == kMaxGamepads);
  EXPECT_TRUE(input.GetGamepadState(0).name == "more");
  EXPECT_TRUE(input.GetGamepadState(1).name == "second");
}

WIESEL_TEST(ActionBoundToNoSuchButtonStaysQuiet) {
  InputSettings settings;
  settings.contexts["pad"].actions = {{"Jump", {}, {-1, 99, GamepadButtonA}}};
  InputManager input;
  input.LoadFromSettings(settings);
  input.AssignPlayer(0, "pad", 0);
  Send<JoystickConnectedEvent>(input, 1, "pad", true);
  EXPECT_TRUE(!input.GetAction("Jump"));
  Send<JoystickButtonPressedEvent>(input, 1, GamepadButtonA);
  EXPECT_TRUE(input.GetActionDown("Jump"));
}

WIESEL_TEST(DroppedFileArrivesWithItsNameOnly) {
  SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
  const std::filesystem::path folder =
      std::filesystem::temp_directory_path() / "wiesel_dropped";
  std::filesystem::remove_all(folder);
  std::filesystem::create_directories(folder / "a folder");
  const std::string name = "ko\xC5\x9Fu 1.replay";
  const std::filesystem::path path =
      folder / std::u8string(name.begin(), name.end());
  std::ofstream(path, std::ios::binary) << std::string("a\0\r\n\xFF", 5);
  std::ofstream(folder / "large") << "x";
  std::filesystem::resize_file(folder / "large",
                               FileDroppedEvent::kMaxBytes + 1);

  SdlAppWindow window({"", {64, 64}, false});
  std::vector<std::pair<std::string, std::optional<std::string>>> dropped;
  window.SetEventHandler([&dropped](Event& event) {
    EventDispatcher(event).Dispatch<FileDroppedEvent>(
        [&dropped](FileDroppedEvent& file) {
          const std::string* content = file.Read();
          dropped.emplace_back(file.GetName(),
                               content ? std::optional(*content) : std::nullopt);
          return false;
        });
  });
  auto text = [](const std::filesystem::path& p) {
    const std::u8string utf8 = p.u8string();
    return std::string(utf8.begin(), utf8.end());
  };
  const std::vector<std::string> paths = {text(path), text(folder / "a folder"),
                                          text(folder / "large"),
                                          text(folder / "gone")};
  for (const std::string& p : paths) {
    SDL_Event event{};
    event.type = SDL_EVENT_DROP_FILE;
    event.drop.data = p.c_str();
    SDL_PushEvent(&event);
  }
  window.OnUpdate();
  EXPECT_TRUE(dropped.size() == 4);
  EXPECT_TRUE(dropped[0].first == name);
  EXPECT_TRUE(dropped[0].second == std::string("a\0\r\n\xFF", 5));
  EXPECT_TRUE(dropped[1].first == "a folder" && !dropped[1].second);
  EXPECT_TRUE(!dropped[2].second && !dropped[3].second);
  std::filesystem::remove_all(folder);
  SDL_ResetHint(SDL_HINT_VIDEO_DRIVER);
}

WIESEL_TEST(CapturedInputLetsGoOfEverything) {
  InputManager input;
  auto press = [&input](KeyCode key) {
    KeyPressedEvent event(key, false);
    input.Track(event);
    input.OnEvent(event);
  };
  press(KeyW);
  MouseButtonPressedEvent click(kMouseButton0);
  input.OnEvent(click);
  EXPECT_TRUE(input.IsKeyPressed(KeyW));
  EXPECT_TRUE(input.IsMouseButtonPressed(kMouseButton0));

  input.SetCaptured(true);
  input.Update();
  EXPECT_TRUE(!input.IsKeyPressed(KeyW));
  EXPECT_TRUE(!input.IsMouseButtonPressed(kMouseButton0));
  // What is typed into a console, which keeps it from OnEvent.
  KeyPressedEvent typed(KeyD, false);
  input.Track(typed);
  EXPECT_TRUE(!input.IsKeyPressed(KeyD));

  input.SetCaptured(false);
  press(KeyD);
  EXPECT_TRUE(input.IsKeyPressed(KeyD));
}

// What a made up gamepad was told last.
struct Motors {
  uint16_t low = 0;
  uint16_t high = 0;
  int calls = 0;
};

WIESEL_TEST(GamepadRumblesUntilItIsToldNotTo) {
  SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
  SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
  SdlAppWindow window({"", {64, 64}, false});
  window.SetEventHandler([](Event&) {});

  Motors motors;
  SDL_VirtualJoystickDesc description;
  SDL_INIT_INTERFACE(&description);
  description.type = SDL_JOYSTICK_TYPE_GAMEPAD;
  description.naxes = SDL_GAMEPAD_AXIS_COUNT;
  description.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
  description.name = "made up";
  description.userdata = &motors;
  description.Rumble = [](void* data, Uint16 low, Uint16 high) {
    auto& told = *static_cast<Motors*>(data);
    told = {low, high, told.calls + 1};
    return true;
  };
  const int jid = static_cast<int>(SDL_AttachVirtualJoystick(&description));
  EXPECT_TRUE(jid != 0);
  auto send = [&window](SDL_EventType type) {
    SDL_Event event{};
    event.type = type;
    SDL_PushEvent(&event);
    window.OnUpdate();
  };
  window.OnUpdate();
  auto still = [&motors] { return motors.low == 0 && motors.high == 0; };

  // Not while somebody uses another window.
  window.RumbleGamepad(jid, 1.0f, 0.5f, 10.0f);
  EXPECT_TRUE(still());
  send(SDL_EVENT_WINDOW_FOCUS_GAINED);
  window.RumbleGamepad(jid, 1.0f, 0.5f, 10.0f);
  EXPECT_TRUE(motors.low == 65535 && motors.high == 32767);
  // Too much is the most there is, and a new call replaces the old one.
  window.RumbleGamepad(jid, -1.0f, 7.0f, 10.0f);
  EXPECT_TRUE(motors.low == 0 && motors.high == 65535);
  window.RumbleGamepad(jid, 1.0f, 1.0f, 0.0f);
  EXPECT_TRUE(still());

  window.RumbleGamepad(jid, 1.0f, 1.0f, 0.03f);
  EXPECT_TRUE(!still());
  std::this_thread::sleep_for(std::chrono::milliseconds(60));
  window.OnUpdate();
  EXPECT_TRUE(still());

  window.RumbleGamepad(jid, 1.0f, 1.0f, 10.0f);
  EXPECT_TRUE(!still());
  send(SDL_EVENT_WINDOW_FOCUS_LOST);
  EXPECT_TRUE(still());

  send(SDL_EVENT_WINDOW_FOCUS_GAINED);
  window.RumbleGamepad(jid, 1.0f, 1.0f, 10.0f);
  EXPECT_TRUE(!still());
  window.StopRumble();
  EXPECT_TRUE(still());

  // One that is gone, and one that never was.
  SDL_DetachVirtualJoystick(jid);
  window.OnUpdate();
  const int calls = motors.calls;
  window.RumbleGamepad(jid, 1.0f, 1.0f, 1.0f);
  window.RumbleGamepad(jid + 100, 1.0f, 1.0f, 1.0f);
  EXPECT_TRUE(motors.calls == calls);
  SDL_ResetHint(SDL_HINT_VIDEO_DRIVER);
  SDL_ResetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS);
}

// All the way through the window, with a gamepad that SDL makes up.
WIESEL_TEST(EveryGamepadButtonArrivesUnderItsCode) {
  SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
  SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
  InputManager input;
  SdlAppWindow window({"", {64, 64}, false});
  window.SetEventHandler([&input](Event& event) { input.OnEvent(event); });

  SDL_VirtualJoystickDesc description;
  SDL_INIT_INTERFACE(&description);
  description.type = SDL_JOYSTICK_TYPE_GAMEPAD;
  description.naxes = SDL_GAMEPAD_AXIS_COUNT;
  description.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
  description.name = "made up";
  const SDL_JoystickID jid = SDL_AttachVirtualJoystick(&description);
  EXPECT_TRUE(jid != 0);
  window.OnUpdate();
  // Somebody may have a real one plugged in.
  int slot = 0;
  while (slot < kMaxGamepads &&
         input.GetGamepadState(slot).jid != static_cast<int>(jid)) {
    slot++;
  }
  EXPECT_TRUE(slot < kMaxGamepads && input.GetGamepadState(slot).connected);

  const std::map<SDL_GamepadButton, GamepadButton> codes = {
      {SDL_GAMEPAD_BUTTON_SOUTH, GamepadButtonA},
      {SDL_GAMEPAD_BUTTON_EAST, GamepadButtonB},
      {SDL_GAMEPAD_BUTTON_WEST, GamepadButtonX},
      {SDL_GAMEPAD_BUTTON_NORTH, GamepadButtonY},
      {SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, GamepadButtonLB},
      {SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, GamepadButtonRB},
      {SDL_GAMEPAD_BUTTON_BACK, GamepadButtonBack},
      {SDL_GAMEPAD_BUTTON_START, GamepadButtonStart},
      {SDL_GAMEPAD_BUTTON_GUIDE, GamepadButtonGuide},
      {SDL_GAMEPAD_BUTTON_LEFT_STICK, GamepadButtonLeftStick},
      {SDL_GAMEPAD_BUTTON_RIGHT_STICK, GamepadButtonRightStick},
      {SDL_GAMEPAD_BUTTON_DPAD_UP, GamepadButtonDPadUp},
      {SDL_GAMEPAD_BUTTON_DPAD_RIGHT, GamepadButtonDPadRight},
      {SDL_GAMEPAD_BUTTON_DPAD_DOWN, GamepadButtonDPadDown},
      {SDL_GAMEPAD_BUTTON_DPAD_LEFT, GamepadButtonDPadLeft},
  };
  EXPECT_TRUE(codes.size() == GamepadButtonCount);
  SDL_Joystick* joystick = SDL_OpenJoystick(jid);
  for (int button = 0; button < SDL_GAMEPAD_BUTTON_COUNT; button++) {
    SDL_SetJoystickVirtualButton(joystick, button, true);
    window.OnUpdate();
    auto code = codes.find(static_cast<SDL_GamepadButton>(button));
    for (GamepadButton other = 0; other < GamepadButtonCount; other++) {
      EXPECT_TRUE(input.IsGamepadButtonPressed(slot, other) ==
                  (code != codes.end() && code->second == other));
    }
    SDL_SetJoystickVirtualButton(joystick, button, false);
    // SDL holds the guide button for a quarter of a second at least.
    for (int i = 0; i < 100; i++) {
      window.OnUpdate();
      input.Update();
      if (code == codes.end() ||
          !input.IsGamepadButtonPressed(slot, code->second)) {
        break;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
  }
  for (int axis = 0; axis < GamepadAxisCount; axis++) {
    SDL_SetJoystickVirtualAxis(joystick, axis, SDL_JOYSTICK_AXIS_MAX);
    window.OnUpdate();
    EXPECT_TRUE(input.GetGamepadAxis(slot, axis) == 1);
  }

  SDL_CloseJoystick(joystick);
  SDL_DetachVirtualJoystick(jid);
  window.OnUpdate();
  EXPECT_TRUE(!input.GetGamepadState(slot).connected);

  // Without a keyboard SDL takes it for an American one.
  EXPECT_TRUE(window.GetKeyName(KeyW) == "W");
  EXPECT_TRUE(window.GetKeyName(KeyLeftShift) == "Left Shift");
  EXPECT_TRUE(window.GetKeyName(KeyUnknown).empty());
  SDL_ResetHint(SDL_HINT_VIDEO_DRIVER);
  SDL_ResetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS);
}

namespace {

void SendTouch(InputManager& input, int finger, TouchPhase phase,
               glm::vec2 position) {
  TouchEvent event(finger, phase, position);
  input.Track(event);
}

}  // namespace

WIESEL_TEST(FingersAreThereWhileTheyAreDown) {
  InputManager input;
  input.Update();
  SendTouch(input, 1, TouchPhase::kDown, {10.0f, 20.0f});
  SendTouch(input, 2, TouchPhase::kDown, {30.0f, 40.0f});
  EXPECT_TRUE(input.touches().size() == 2);

  input.Update();
  SendTouch(input, 2, TouchPhase::kMoved, {31.0f, 41.0f});
  SendTouch(input, 1, TouchPhase::kUp, {10.0f, 20.0f});
  EXPECT_TRUE(input.touches().size() == 1);
  EXPECT_TRUE(input.touches()[0].id == 2);
  EXPECT_TRUE(input.touches()[0].position == glm::vec2(31.0f, 41.0f));

  input.Update();
  SendTouch(input, 2, TouchPhase::kCancelled, {31.0f, 41.0f});
  EXPECT_TRUE(input.touches().empty());
}

WIESEL_TEST(TapWithinOneFrameIsThereForThatFrame) {
  InputManager input;
  input.Update();
  SendTouch(input, 1, TouchPhase::kDown, {5.0f, 5.0f});
  SendTouch(input, 1, TouchPhase::kUp, {5.0f, 5.0f});
  EXPECT_TRUE(input.touches().size() == 1);
  input.Update();
  EXPECT_TRUE(input.touches().empty());
}

WIESEL_TEST(FingersAreGoneWhenTheGameLosesThem) {
  InputManager input;
  input.Update();
  SendTouch(input, 1, TouchPhase::kDown, {5.0f, 5.0f});
  input.SetCaptured(true);
  EXPECT_TRUE(input.touches().empty());
  SendTouch(input, 2, TouchPhase::kDown, {5.0f, 5.0f});
  EXPECT_TRUE(input.touches().empty());
  input.SetCaptured(false);

  SendTouch(input, 3, TouchPhase::kDown, {5.0f, 5.0f});
  WindowFocusLostEvent lost;
  input.Track(lost);
  EXPECT_TRUE(input.touches().empty());
}

WIESEL_TEST(LastFingerIsTheMouse) {
  using Step = TouchMouse::Step;
  using enum Step::Kind;
  const glm::vec2 stick(100.0f, 500.0f);
  const glm::vec2 button(800.0f, 300.0f);
  TouchMouse mouse;
  EXPECT_TRUE(mouse.OnTouch(1, TouchPhase::kDown, stick) ==
              std::vector<Step>({{kMove, stick}, {kPress, stick}}));
  // The thumb on the stick stays down, and nothing under it gets a click.
  EXPECT_TRUE(mouse.OnTouch(2, TouchPhase::kDown, button) ==
              std::vector<Step>({{kMove, button},
                                 {kRelease, button},
                                 {kPress, button}}));
  EXPECT_TRUE(mouse.OnTouch(1, TouchPhase::kMoved, stick).empty());
  EXPECT_TRUE(mouse.OnTouch(1, TouchPhase::kUp, stick).empty());
  EXPECT_TRUE(mouse.OnTouch(2, TouchPhase::kUp, button) ==
              std::vector<Step>({{kMove, button}, {kRelease, button}}));

  // A gesture of the system does not click.
  mouse.OnTouch(3, TouchPhase::kDown, button);
  const std::vector<Step> cancelled =
      mouse.OnTouch(3, TouchPhase::kCancelled, button);
  EXPECT_TRUE(cancelled.size() == 2);
  EXPECT_TRUE(cancelled[0].kind == kMove && cancelled[0].position != button);
}

WIESEL_TEST(NothingIsHoveredAfterAFinger) {
  InputManager input;
  EXPECT_TRUE(input.HasPointer());
  input.Update();
  Press(input);
  MouseMovedEvent touched(5.0, 5.0, 0.0, 0.0, CursorModeNormal, true);
  input.OnEvent(touched);
  EXPECT_TRUE(input.HasPointer());

  // The frame it is let go in still needs it for the click.
  input.Update();
  Release(input);
  EXPECT_TRUE(input.HasPointer());
  input.Update();
  EXPECT_TRUE(!input.HasPointer());

  MouseMovedEvent moved(6.0, 6.0, 0.0, 0.0, CursorModeNormal);
  input.OnEvent(moved);
  EXPECT_TRUE(input.HasPointer());
}

WIESEL_TEST(ButtonKnowsThatItWasPressedAgain) {
  InputManager input;
  const MouseCode left = MouseCode::kMouseButtonLeft;
  input.Update();
  Press(input);
  EXPECT_TRUE(!input.WasMouseButtonPressedAgain(left));
  input.Update();
  Release(input);
  Press(input);
  EXPECT_TRUE(input.WasMouseButtonPressedAgain(left));
  input.Update();
  EXPECT_TRUE(!input.WasMouseButtonPressedAgain(left));
}
