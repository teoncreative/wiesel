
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

#include "w_events.h"
#include "w_pch.h"

namespace wiesel {
class KeyEvent : public Event {
 public:
  WIESEL_GETTER_FN KeyCode GetKeyCode() const { return m_KeyCode; }

  EVENT_CLASS_CATEGORY(EventCategory::kEventCategoryKeyboard |
                       EventCategory::kEventCategoryInput)
 protected:
  KeyEvent(const KeyCode keycode) : m_KeyCode(keycode) {}

  KeyCode m_KeyCode;
};

class KeyPressedEvent : public KeyEvent {
 public:
  KeyPressedEvent(const KeyCode keycode, bool isRepeat = false)
      : KeyEvent(keycode), m_IsRepeat(isRepeat) {}

  WIESEL_GETTER_FN bool IsRepeat() const { return m_IsRepeat; }

  EVENT_CLASS_TYPE(KeyPressed)
 private:
  bool m_IsRepeat;
};

class KeyReleasedEvent : public KeyEvent {
 public:
  KeyReleasedEvent(const KeyCode keycode) : KeyEvent(keycode) {}

  EVENT_CLASS_TYPE(KeyReleased)
};

// What the keyboard writes, in UTF-8. The one of a phone may send whole words.
class TextTypedEvent : public Event {
 public:
  explicit TextTypedEvent(std::string text) : text_(std::move(text)) {}

  WIESEL_GETTER_FN const std::string& text() const { return text_; }

  EVENT_CLASS_TYPE(TextTyped)
  EVENT_CLASS_CATEGORY(kEventCategoryKeyboard | kEventCategoryInput)
 private:
  std::string text_;
};
}  // namespace wiesel
