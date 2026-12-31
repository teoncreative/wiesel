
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

#include "w_pch.h"

namespace wiesel {

// Keeps what the GPU may still use for a few frames. Safe to push to from any
// thread: assets that load in the background replace what was there before.
class DeletionQueue {
 public:
  using DeleteFn = std::function<void()>;

  void Push(DeleteFn fn, uint32_t frames_to_wait = 2) {
    std::lock_guard lock(mutex_);
    entries_.push_back({std::move(fn), frames_to_wait});
  }

  template <typename T>
  void Defer(std::unique_ptr<T> obj, uint32_t frames_to_wait = 2) {
    Push([held = std::shared_ptr<T>(std::move(obj))]() mutable { held.reset(); },
         frames_to_wait);
  }

  // Call once per frame after presenting. Ticks down all counters and
  // executes deletions whose wait has expired.
  // Safe against re-entrant Push() calls from within fn().
  void Flush() {
    // Swap out so new entries pushed during execution don't invalidate iteration
    std::vector<Entry> current = TakeAll();
    for (auto& entry : current) {
      if (entry.frames_remaining == 0) {
        entry.fn();
      } else {
        Push(std::move(entry.fn), entry.frames_remaining - 1);
      }
    }
  }

  // Force-delete everything immediately (e.g. on shutdown).
  // Keeps flushing until empty since deletions can cascade.
  void FlushAll() {
    while (Size() > 0) {
      // Gone before the next look at the size: what an entry holds may push
      // more when it is released.
      std::vector<Entry> current = TakeAll();
      for (auto& entry : current) {
        entry.fn();
      }
    }
  }

  size_t Size() const {
    std::lock_guard lock(mutex_);
    return entries_.size();
  }

 private:
  struct Entry {
    DeleteFn fn;
    uint32_t frames_remaining;
  };

  std::vector<Entry> TakeAll() {
    std::lock_guard lock(mutex_);
    return std::exchange(entries_, {});
  }

  mutable std::mutex mutex_;
  std::vector<Entry> entries_;
};

}  // namespace wiesel