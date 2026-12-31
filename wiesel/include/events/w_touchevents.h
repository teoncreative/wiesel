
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

#include "events/w_events.h"
#include "w_pch.h"

namespace wiesel {

// Cancelled is a finger the system took for itself, such as for a gesture.
enum class TouchPhase : uint8_t { kDown, kMoved, kUp, kCancelled };

class TouchEvent : public Event {
 public:
  TouchEvent(int finger, TouchPhase phase, const glm::vec2& position)
      : finger_(finger), phase_(phase), position_(position) {}

  // Every finger that goes down gets the next number, starting with 1.
  WIESEL_GETTER_FN int finger() const { return finger_; }

  WIESEL_GETTER_FN TouchPhase phase() const { return phase_; }

  // In pixels, like the position of the mouse.
  WIESEL_GETTER_FN const glm::vec2& position() const { return position_; }

  EVENT_CLASS_TYPE(Touch)
  EVENT_CLASS_CATEGORY(kEventCategoryInput)
 private:
  int finger_;
  TouchPhase phase_;
  glm::vec2 position_;
};

}  // namespace wiesel
