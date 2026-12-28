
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
#include "rendering/w_renderer.h"
#include "w_pch.h"

namespace wiesel {
class Layer {
 public:
  explicit Layer(const std::string& layer_name) : layer_name_(layer_name) {}

  virtual ~Layer() {}

  virtual void OnAttach() {}

  virtual void OnDetach() {}

  virtual void OnUpdate(float_t delta_time) {}

  virtual void OnEvent(Event& event) {}

  virtual void OnPrePresent() {}

  virtual void OnBeginPresent() {}

  virtual void OnPresent() {}

  virtual void OnPostPresent() {}

  // After every frame, also when nothing was drawn: without a window or while
  // it is minimized.
  virtual void OnFrameEnd() {}

 protected:
  friend class Application;

  uint32_t id_ = -1;
  std::string layer_name_;  // used to debug
};
}  // namespace wiesel