//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

//
// The editor undo stack. Every operation on it is deferred to Flush, which is
// the part that catches callers out: the current index does not move when you
// call Undo, so a loop that waits for it to reach a target never ends and
// allocates a pending entry every time round. JumpTo exists so no caller has
// to know that.
//

#include "w_test.h"
#include "w_undo.h"

using namespace wiesel;
using namespace wiesel::editor;

namespace {

// Appends its label to a shared log on execute and removes it on undo, so a
// test can read back exactly which commands ran and in which order.
class RecordingCommand : public IEditorCommand {
 public:
  RecordingCommand(std::string label, std::string* log)
      : label_(std::move(label)), log_(log) {}

  void Execute() override { *log_ += label_; }

  void Undo() override {
    size_t at = log_->rfind(label_);
    if (at != std::string::npos) {
      log_->erase(at, label_.size());
    }
  }

  std::string GetDescription() const override { return label_; }

 private:
  std::string label_;
  std::string* log_;
};

void Push(CommandStack& stack, const char* label, std::string* log) {
  stack.Execute(std::make_unique<RecordingCommand>(label, log));
  stack.Flush();
}

}  // namespace

WIESEL_TEST(UndoAppliesOneCommandAtATime) {
  CommandStack stack;
  std::string log;
  Push(stack, "a", &log);
  Push(stack, "b", &log);
  EXPECT_TRUE(log == "ab");

  stack.Undo();
  stack.Flush();
  // Exactly one command comes off, not the whole stack.
  EXPECT_TRUE(log == "a");
  EXPECT_TRUE(stack.GetCurrentIndex() == 0);

  stack.Undo();
  stack.Flush();
  EXPECT_TRUE(log.empty());
  EXPECT_TRUE(stack.GetCurrentIndex() == -1);
}

// Undo past the start has to stop rather than run off the front.
WIESEL_TEST(UndoStopsAtTheStart) {
  CommandStack stack;
  std::string log;
  Push(stack, "a", &log);

  for (int i = 0; i < 5; i++) {
    stack.Undo();
  }
  stack.Flush();

  EXPECT_TRUE(log.empty());
  EXPECT_TRUE(stack.GetCurrentIndex() == -1);
  EXPECT_TRUE(!stack.CanUndo());
}

// Jumping backward through the history panel. The count has to be worked out
// before anything is queued, because the index does not move until Flush.
WIESEL_TEST(JumpToWalksBackToTheRequestedIndex) {
  CommandStack stack;
  std::string log;
  Push(stack, "a", &log);
  Push(stack, "b", &log);
  Push(stack, "c", &log);
  Push(stack, "d", &log);

  stack.JumpTo(1);
  stack.Flush();

  EXPECT_TRUE(log == "ab");
  EXPECT_TRUE(stack.GetCurrentIndex() == 1);
}

WIESEL_TEST(JumpToWalksForwardToTheRequestedIndex) {
  CommandStack stack;
  std::string log;
  Push(stack, "a", &log);
  Push(stack, "b", &log);
  Push(stack, "c", &log);

  stack.JumpTo(-1);
  stack.Flush();
  EXPECT_TRUE(log.empty());

  stack.JumpTo(2);
  stack.Flush();
  EXPECT_TRUE(log == "abc");
  EXPECT_TRUE(stack.GetCurrentIndex() == 2);
}

// Jumping to where it already is must be a no-op rather than a step either way.
WIESEL_TEST(JumpToCurrentIndexChangesNothing) {
  CommandStack stack;
  std::string log;
  Push(stack, "a", &log);
  Push(stack, "b", &log);

  stack.JumpTo(stack.GetCurrentIndex());
  stack.Flush();

  EXPECT_TRUE(log == "ab");
  EXPECT_TRUE(stack.GetCurrentIndex() == 1);
}

// Out of range targets clamp instead of running away, which is what the old
// index-watching loops did.
WIESEL_TEST(JumpToClampsOutOfRangeTargets) {
  CommandStack stack;
  std::string log;
  Push(stack, "a", &log);
  Push(stack, "b", &log);

  stack.JumpTo(-50);
  stack.Flush();
  EXPECT_TRUE(log.empty());

  stack.JumpTo(50);
  stack.Flush();
  EXPECT_TRUE(log == "ab");
  EXPECT_TRUE(stack.GetCurrentIndex() == 1);
}

// Executing after an undo drops the commands that were undone, so redo cannot
// resurrect a branch that no longer applies.
WIESEL_TEST(ExecutingAfterUndoDiscardsTheRedoBranch) {
  CommandStack stack;
  std::string log;
  Push(stack, "a", &log);
  Push(stack, "b", &log);

  stack.Undo();
  stack.Flush();
  Push(stack, "c", &log);

  EXPECT_TRUE(log == "ac");
  EXPECT_TRUE(!stack.CanRedo());
  EXPECT_TRUE(stack.GetHistory().size() == 2);
}
