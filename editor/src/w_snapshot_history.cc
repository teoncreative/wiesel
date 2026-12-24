//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "w_snapshot_history.h"

namespace wiesel::editor {

namespace {

constexpr size_t kMaxSteps = 128;

}  // namespace

void SnapshotHistory::Reset(std::string snapshot) {
  current_ = std::move(snapshot);
  saved_ = current_;
  undo_.clear();
  redo_.clear();
  pending_ = false;
  dirty_ = false;
}

void SnapshotHistory::Commit(std::string now) {
  pending_ = false;
  if (now == current_) {
    return;
  }
  undo_.push_back(std::move(current_));
  if (undo_.size() > kMaxSteps) {
    undo_.erase(undo_.begin());
  }
  redo_.clear();
  current_ = std::move(now);
  dirty_ = current_ != saved_;
}

const std::string* SnapshotHistory::Undo() {
  return Step(undo_, redo_);
}

const std::string* SnapshotHistory::Redo() {
  return Step(redo_, undo_);
}

const std::string* SnapshotHistory::Step(std::vector<std::string>& from,
                                         std::vector<std::string>& to) {
  if (from.empty()) {
    return nullptr;
  }
  to.push_back(std::move(current_));
  current_ = std::move(from.back());
  from.pop_back();
  dirty_ = current_ != saved_;
  return &current_;
}

void SnapshotHistory::MarkSaved() {
  saved_ = current_;
  dirty_ = false;
}

}  // namespace wiesel::editor
