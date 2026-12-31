
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "input/w_touch_mouse.h"

namespace wiesel {

std::vector<TouchMouse::Step> TouchMouse::OnTouch(int finger, TouchPhase phase,
                                                  const glm::vec2& position) {
  using enum Step::Kind;
  // Nothing is there, so letting go does not click on anything.
  const glm::vec2 kNowhere(-1.0f);

  if (phase == TouchPhase::kDown) {
    std::vector<Step> steps = {{kMove, position}};
    if (finger_) {
      // Only after the move, or it would click on what the other finger holds.
      steps.push_back({kRelease, position});
    }
    steps.push_back({kPress, position});
    finger_ = finger;
    return steps;
  }
  if (finger != finger_) {
    return {};
  }
  switch (phase) {
    case TouchPhase::kMoved:
      return {{kMove, position}};
    case TouchPhase::kUp:
      finger_.reset();
      return {{kMove, position}, {kRelease, position}};
    default:
      finger_.reset();
      return {{kMove, kNowhere}, {kRelease, kNowhere}};
  }
}

}  // namespace wiesel
