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
#include "game/w_game_info.h"
#include "w_test.h"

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
  input.TrackKeys(pressed);
  EXPECT_TRUE(input.IsKeyPressed(KeyLeftControl));
  EXPECT_TRUE(!input.IsKeyPressed(KeyRightControl));
  input.Update();
  EXPECT_TRUE(input.IsKeyPressed(KeyLeftControl));
  KeyReleasedEvent released(KeyLeftControl);
  input.TrackKeys(released);
  input.Update();
  EXPECT_TRUE(!input.IsKeyPressed(KeyLeftControl));
}

WIESEL_TEST(NoKeyIsHeldOnceTheWindowLostTheFocus) {
  InputManager input;
  KeyPressedEvent pressed(KeyLeftControl, false);
  input.TrackKeys(pressed);
  WindowFocusLostEvent lost;
  input.TrackKeys(lost);
  EXPECT_TRUE(!input.IsKeyPressed(KeyLeftControl));
}
