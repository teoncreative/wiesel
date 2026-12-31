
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

#include "util/w_keycodes.h"
#include "util/w_utils.h"
#include "w_pch.h"

namespace wiesel {
// https://github.com/TheCherno/Hazel/tree/e4b0493999206bd2c3ff9d30fa333bcf81f313c8/Hazel/src/Hazel/Events
// Event system on Hazel is a great fit for what we want to do, i'll be improving it to fit our needs over time

enum class EventType {
  AppRecreateSwapChains,
  WindowClosed,
  WindowResized,
  WindowMinimized,
  WindowRestored,
  KeyPressed,
  KeyReleased,
  TextTyped,
  MouseButtonPressed,
  MouseButtonReleased,
  MouseMoved,
  MouseScrolled,
  ScriptsReloaded,
  JoystickConnected,
  JoystickDisconnected,
  JoystickButtonPressed,
  JoystickButtonReleased,
  JoystickAxisMoved,
  JoystickHatChanged,
  PipelineRecreated,
  WindowFocusGained,
  WindowFocusLost,
  AssetUnloaded,
  NetworkClientConnected,
  NetworkClientDisconnected,
  NetworkConnectedToServer,
  NetworkDisconnectedFromServer,
  NetworkServerStarted,
  NetworkServerStopped,
  MatchmakingUpdate,
  FileDropped,
  Touch,
  Background
};

enum EventCategory {
  kEventCategoryApp = BIT(0),
  kEventCategoryEngine = BIT(0),
  kEventCategoryInput = BIT(1),
  kEventCategoryKeyboard = BIT(2),
  kEventCategoryMouse = BIT(3),
  kEventCategoryMouseButton = BIT(4),
  kEventCategoryNetwork = BIT(5)
};

class Event {
 public:
  virtual ~Event() = default;

  bool handled_ = false;

  virtual const char* GetEventName() const = 0;
  virtual EventType GetEventType() const = 0;
  virtual int GetCategoryFlags() const = 0;

  bool IsInCategory(EventCategory category) {
    return GetCategoryFlags() & category;
  }
};

class EventDispatcher {
 public:
  EventDispatcher(Event& event) : event_(event) {}

  // F will be deduced by the compiler
  template <typename T, typename F>
  bool Dispatch(const F& func) {
    if (event_.GetEventType() == T::GetStaticType()) {
      event_.handled_ |= func(static_cast<T&>(event_));
      return true;
    }
    return false;
  }

 private:
  Event& event_;
};

#define EVENT_CLASS_TYPE(type)                        \
  static EventType GetStaticType() {                  \
    return EventType::type;                           \
  }                                                   \
  virtual EventType GetEventType() const override {   \
    return GetStaticType();                           \
  }                                                   \
  virtual const char* GetEventName() const override { \
    return #type;                                     \
  }

#define EVENT_CLASS_CATEGORY(category)            \
  virtual int GetCategoryFlags() const override { \
    return category;                              \
  }

}  // namespace wiesel
