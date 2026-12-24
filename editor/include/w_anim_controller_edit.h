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

#include <memory>
#include <string>

#include "animation/w_animation_controller.h"
#include "w_snapshot_history.h"

// Edits of an AnimationController that touch more than one field, and the copy
// they are made on. No ImGui in here, so the tests drive it.
namespace wiesel::editor {

// What a new asset starts with: one empty layer called "Base".
AnimationController MakeAnimationController();

// Gives every state and transition of a layer an id of its own, which is how
// the graph names them. Ids that are fine stay.
void AssignEditorIds(AnimationLayer& layer);

// Takes an entry of a list to another place in it.
template <typename T>
void MoveEntry(std::vector<T>& list, size_t from, size_t to) {
  if (from >= list.size() || to >= list.size()) {
    return;
  }
  auto begin = list.begin();
  if (from < to) {
    std::rotate(begin + from, begin + from + 1, begin + to + 1);
  } else {
    std::rotate(begin + to, begin + from, begin + from + 1);
  }
}

// `wanted`, or with a number behind it when `taken` says it is in use.
std::string FreeName(const std::string& wanted,
                     const std::function<bool(const std::string&)>& taken);

// The edits below that take a name refuse an empty one and one that is in
// use, and return whether they did anything.

int32_t AddLayer(AnimationController& controller);
bool RenameLayer(AnimationController& controller, size_t layer,
                 const std::string& name);

// `id` is the editor id of a state or a transition. Null for one that is not
// there.
AnimationState* FindState(AnimationLayer& layer, int32_t id);
AnimationTransition* FindTransition(AnimationLayer& layer, int32_t id);

// The first state of a layer becomes its default. Returns the id.
int32_t AddState(AnimationLayer& layer, glm::vec2 position);
// Follows the name into the default state and the transitions.
bool RenameState(AnimationLayer& layer, int32_t id, const std::string& name);
// Takes the transitions from and to it along, and makes the first one left
// the default when it was that.
void RemoveState(AnimationLayer& layer, int32_t id);

// `from` empty for any state. Returns the id.
int32_t AddTransition(AnimationLayer& layer, const std::string& from,
                      const std::string& to);
void RemoveTransition(AnimationLayer& layer, int32_t id);
// The transitions that can be taken in a state, in the order they are tried.
std::vector<int32_t> TransitionsOutOf(const AnimationLayer& layer,
                                      const std::string& state);
// Makes one be tried before or after its neighbor in that order.
void MoveTransition(AnimationLayer& layer, const std::string& state, int32_t id,
                    bool earlier);

std::string AddParameter(AnimationController& controller, AnimParamType type);
// Follows the name to everything that reads the parameter.
bool RenameParameter(AnimationController& controller, std::string from,
                     const std::string& to);

// Makes a condition ask for a parameter, with an operator and a value that
// fit its type. Keeps them when the type is the same as before.
void SetConditionParameter(TransitionCondition& condition,
                           const std::string& name, AnimParamType type);

RigConstraint& AddConstraint(AnimationController& controller,
                             decltype(RigConstraint::settings) settings);
const char* ConstraintTypeName(const RigConstraint& constraint);

// The controller an editor window works on. Animators take another object for
// another controller, so what they play is never changed: edits go into a
// copy, and a new copy of that is handed out when there is something new.
class ControllerDraft {
 public:
  void Open(const AnimationController& saved);

  AnimationController& data() { return data_; }

  const AnimationController& data() const { return data_; }

  // Call after a change of data(). Publish and Commit do nothing without.
  void Touch();

  // The same for one that makes no difference to an animator.
  void TouchLayout() { history_.Touch(); }

  // A copy to give to the animators, null when they have the latest.
  std::shared_ptr<AnimationController> Publish();

  // Makes what changed since the last call one undo step.
  void Commit();
  // Whether there was anything to go to.
  bool Undo();
  bool Redo();
  // Back to what is in the file, which can be undone.
  void Revert();

  void MarkSaved();

  const SnapshotHistory& history() const { return history_; }

 private:
  std::string Snapshot() const;
  bool Restore(const std::string* snapshot);

  AnimationController data_;
  SnapshotHistory history_;
  bool unpublished_ = false;
};

}  // namespace wiesel::editor
