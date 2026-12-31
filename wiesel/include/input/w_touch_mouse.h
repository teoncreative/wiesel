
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

#include "events/w_touchevents.h"
#include "w_pch.h"

namespace wiesel {

// Lets a finger be the mouse, so that everything made for a mouse works with a
// touchscreen. It is the finger that went down last: with a thumb resting on a
// stick, another one can still press a button.
class TouchMouse {
 public:
  struct Step {
    enum class Kind : uint8_t { kMove, kPress, kRelease };

    Kind kind;
    glm::vec2 position;  // the mouse is there from now on

    bool operator==(const Step&) const = default;
  };

  // What the mouse does because of it, in this order.
  std::vector<Step> OnTouch(int finger, TouchPhase phase,
                            const glm::vec2& position);

 private:
  std::optional<int> finger_;
};

}  // namespace wiesel
