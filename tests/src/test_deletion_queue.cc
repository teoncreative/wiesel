//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include <atomic>
#include <thread>

#include "rendering/w_deletion_queue.h"
#include "w_test.h"

using namespace wiesel;

namespace {

// Like an image view: letting go of it queues the real deletion.
struct Chained {
  Chained(DeletionQueue& queue, int& deleted)
      : queue(queue), deleted(deleted) {}

  ~Chained() {
    queue.Push([this_deleted = &deleted]() { (*this_deleted)++; });
  }

  DeletionQueue& queue;
  int& deleted;
};

}  // namespace

WIESEL_TEST(FlushAllLeavesNothingBehind) {
  DeletionQueue queue;
  int deleted = 0;
  for (int i = 0; i < 3; i++) {
    queue.Push([held = std::make_shared<Chained>(queue, deleted)]() {});
  }
  queue.FlushAll();
  EXPECT_TRUE(queue.Size() == 0);
  EXPECT_TRUE(deleted == 3);
}

WIESEL_TEST(DeletionWaitsForItsFrames) {
  DeletionQueue queue;
  bool deleted = false;
  queue.Push([&]() { deleted = true; }, 2);
  queue.Flush();
  queue.Flush();
  EXPECT_TRUE(!deleted);
  queue.Flush();
  EXPECT_TRUE(deleted && queue.Size() == 0);
}

WIESEL_TEST(DeletionsCanComeFromAnyThread) {
  DeletionQueue queue;
  std::atomic<int> deleted = 0;
  std::vector<std::thread> threads;
  for (int t = 0; t < 4; t++) {
    threads.emplace_back([&]() {
      for (int i = 0; i < 2000; i++) {
        queue.Push([&]() { deleted++; }, 1);
      }
    });
  }
  for (int i = 0; i < 200; i++) {
    queue.Flush();
  }
  for (std::thread& thread : threads) {
    thread.join();
  }
  queue.FlushAll();
  EXPECT_TRUE(deleted == 8000);
}
