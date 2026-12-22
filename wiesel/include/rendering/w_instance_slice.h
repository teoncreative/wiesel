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

#include <cstdint>

namespace wiesel {

// Hands out one frame's slice of the instance buffer. The capacity only
// changes between frames: draws already recorded, and descriptors already
// built, point at the buffer the frame started with.
class InstanceSliceAllocator {
 public:
  explicit InstanceSliceAllocator(uint32_t capacity = 0)
      : capacity_(capacity) {}

  // Starts a frame. Returns true when the capacity went up, to at least twice
  // what the last frame asked for. The caller then replaces the buffer.
  bool BeginFrame() {
    uint32_t wanted = capacity_;
    while (wanted != 0 && requested_ * 2 > wanted) {
      wanted *= 2;
    }
    next_ = 0;
    requested_ = 0;
    if (wanted == capacity_) {
      return false;
    }
    capacity_ = wanted;
    return true;
  }

  // Takes `count` slots. False when the slice is full: the caller skips the
  // draw, and the next frame starts with room for it.
  bool Reserve(uint32_t count, uint32_t& out_first) {
    requested_ += count;
    if (count > capacity_ - next_) {
      return false;
    }
    out_first = next_;
    next_ += count;
    return true;
  }

  uint32_t capacity() const { return capacity_; }

 private:
  uint32_t capacity_ = 0;
  uint32_t next_ = 0;
  // Everything asked for this frame, refused requests included.
  uint64_t requested_ = 0;
};

}  // namespace wiesel
