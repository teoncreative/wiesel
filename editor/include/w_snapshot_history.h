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

#include <string>
#include <vector>

namespace wiesel::editor {

// Undo for an asset window: every step is the whole asset in its saved form.
class SnapshotHistory {
 public:
  // Starts over with what is in the file.
  void Reset(std::string snapshot);

  // Something changed. A drag calls this every frame and is one step, taken
  // by the next Commit.
  void Touch() { pending_ = true; }

  bool IsPending() const { return pending_; }

  // Ends the edit that Touch began, `now` is what it led to.
  void Commit(std::string now);

  // What to go back or forward to, null when there is nothing. Commit first.
  const std::string* Undo();
  const std::string* Redo();

  bool CanUndo() const { return pending_ || !undo_.empty(); }

  bool CanRedo() const { return !redo_.empty(); }

  void MarkSaved();

  // What is in the file.
  const std::string& saved() const { return saved_; }

  bool IsDirty() const { return pending_ || dirty_; }

 private:
  const std::string* Step(std::vector<std::string>& from,
                          std::vector<std::string>& to);

  std::string current_;
  std::string saved_;
  std::vector<std::string> undo_;
  std::vector<std::string> redo_;
  bool pending_ = false;
  bool dirty_ = false;
};

}  // namespace wiesel::editor
