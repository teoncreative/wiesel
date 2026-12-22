//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//
// The instance buffer must never be swapped in the middle of a frame, so its
// size is decided when a frame starts, from what the last one asked for.

#include "rendering/w_instance_slice.h"
#include "w_test.h"

using namespace wiesel;

WIESEL_TEST(InstanceSliceHandsOutConsecutiveRanges) {
  InstanceSliceAllocator slices(16);
  uint32_t first = 99;
  EXPECT_TRUE(slices.Reserve(4, first));
  EXPECT_TRUE(first == 0);
  EXPECT_TRUE(slices.Reserve(2, first));
  EXPECT_TRUE(first == 4);

  // A new frame starts from the top again, with the size unchanged.
  EXPECT_TRUE(!slices.BeginFrame());
  EXPECT_TRUE(slices.Reserve(1, first));
  EXPECT_TRUE(first == 0);
}

WIESEL_TEST(InstanceSliceGrowsAheadOfNeed) {
  InstanceSliceAllocator slices(16);
  uint32_t first = 0;
  // Half used is fine as it is.
  EXPECT_TRUE(slices.Reserve(8, first));
  EXPECT_TRUE(!slices.BeginFrame());
  EXPECT_TRUE(slices.capacity() == 16);

  // More than half: the next frame gets twice the room before it is needed.
  EXPECT_TRUE(slices.Reserve(9, first));
  EXPECT_TRUE(slices.BeginFrame());
  EXPECT_TRUE(slices.capacity() == 32);
}

WIESEL_TEST(InstanceSliceRefusesInsteadOfGrowingMidFrame) {
  InstanceSliceAllocator slices(16);
  uint32_t first = 7;
  EXPECT_TRUE(slices.Reserve(10, first));
  EXPECT_TRUE(!slices.Reserve(10, first));
  // The capacity holds for the rest of the frame, and what still fits is
  // still handed out.
  EXPECT_TRUE(slices.capacity() == 16);
  EXPECT_TRUE(slices.Reserve(6, first));
  EXPECT_TRUE(first == 10);

  // The refused request counts: 26 asked for, so 64 gives the headroom.
  EXPECT_TRUE(slices.BeginFrame());
  EXPECT_TRUE(slices.capacity() == 64);
  EXPECT_TRUE(slices.Reserve(26, first));
}
