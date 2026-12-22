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

#include "physics/w_collider.h"
#include "rendering/w_mesh_renderer.h"
#include "scene/w_prefab.h"
#include "scene/w_scene.h"
#include "scene/w_scene_serializer.h"
#include "ui/w_canvas.h"
#include "ui/w_navigable.h"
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

// --- Hierarchy moves ---
//
// The command itself finds its scene through the engine, which tests do not
// start. What it does once it has the scene is HierarchySpot, tested here.

namespace {

// Names of the roots in order, as the hierarchy panel lists them.
std::string RootNames(Scene& scene) {
  std::string names;
  for (entt::entity handle : scene.GetSceneHierarchy()) {
    Entity entity{handle, &scene};
    if (!entity.GetParent()) {
      names += entity.GetName();
    }
  }
  return names;
}

}  // namespace

// Reparenting rewrites the local transform, so undoing it has to bring back
// the values as well as the place.
WIESEL_TEST(HierarchySpotRestoresPlaceAndTransform) {
  Scene scene;
  Entity a = scene.CreateEntity("a");
  Entity moved = scene.CreateEntity("m");
  Entity c = scene.CreateEntity("c");
  Entity parent = scene.CreateEntity("p");
  parent.GetComponent<TransformComponent>().SetPosition({10.0f, 0.0f, -4.0f});
  parent.GetComponent<TransformComponent>().SetRotation({0.0f, 30.0f, 0.0f});
  auto& transform = moved.GetComponent<TransformComponent>();
  transform.SetPosition({1.0f, 2.0f, 3.0f});
  transform.SetRotation({15.0f, 45.0f, 5.0f});
  transform.SetScale({2.0f, 1.0f, 0.5f});

  HierarchySpot spot = HierarchySpot::Of(moved);
  EXPECT_TRUE(scene.PlaceEntity(moved.handle(), parent.handle(),
                                EntityPlacement::LastChild));
  EXPECT_TRUE(RootNames(scene) == "acp");
  // Now relative to the parent, so no longer what it was.
  EXPECT_TRUE(transform.GetPosition() != glm::vec3(1.0f, 2.0f, 3.0f));
  EXPECT_TRUE(!HierarchySpot::Of(moved).SamePlace(spot));

  EXPECT_TRUE(spot.Restore(scene, moved.handle()));
  EXPECT_TRUE(RootNames(scene) == "amcp");
  EXPECT_TRUE(transform.GetPosition() == glm::vec3(1.0f, 2.0f, 3.0f));
  EXPECT_TRUE(transform.GetRotation() == glm::vec3(15.0f, 45.0f, 5.0f));
  EXPECT_TRUE(transform.GetScale() == glm::vec3(2.0f, 1.0f, 0.5f));
  EXPECT_TRUE(HierarchySpot::Of(moved).SamePlace(spot));
}

// Other undo steps can delete and restore the neighbors in between, which
// gives them new handles. The spot names them by id for that reason.
WIESEL_TEST(HierarchySpotFindsNeighborsThatWereRecreated) {
  Scene scene;
  Entity a = scene.CreateEntity("a");
  Entity moved = scene.CreateEntity("m");
  Entity c = scene.CreateEntity("c");
  Entity parent = scene.CreateEntity("p");
  urkern::UUID a_id = a.GetUUID();
  urkern::UUID c_id = c.GetUUID();

  HierarchySpot spot = HierarchySpot::Of(moved);
  scene.PlaceEntity(moved.handle(), parent.handle(),
                    EntityPlacement::LastChild);

  for (Entity neighbor : {a, c}) {
    nlohmann::json saved = Prefab::SerializeEntityTree(neighbor);
    scene.RemoveEntity(neighbor.handle());
    scene.ProcessDestroyQueue();
    Prefab::DeserializeEntityTree(scene, saved, EntityIds::Keep);
  }
  EXPECT_TRUE(RootNames(scene) == "pac");

  EXPECT_TRUE(spot.Restore(scene, moved.handle()));
  EXPECT_TRUE(RootNames(scene) == "pamc");
  EntityPlace place = scene.GetEntityPlace(moved.handle());
  EXPECT_TRUE(place.previous == scene.FindEntityByUUID(a_id));
  EXPECT_TRUE(place.next == scene.FindEntityByUUID(c_id));
}

// A place the hierarchy no longer allows is left alone, transform included.
WIESEL_TEST(HierarchySpotRefusesWhatWouldNestAnEntityInItself) {
  Scene scene;
  Entity parent = scene.CreateEntity("p");
  Entity child = scene.CreateEntity("c");
  scene.LinkEntities(parent.handle(), child.handle());

  // The child's spot is under the parent. Then the two trade places.
  HierarchySpot spot = HierarchySpot::Of(Entity{child.handle(), &scene});
  scene.PlaceEntity(child.handle(), parent.handle(), EntityPlacement::After);
  scene.PlaceEntity(parent.handle(), child.handle(),
                    EntityPlacement::LastChild);
  auto& transform = child.GetComponent<TransformComponent>();
  transform.SetPosition({7.0f, 8.0f, 9.0f});

  EXPECT_TRUE(!spot.Restore(scene, child.handle()));
  EXPECT_TRUE(RootNames(scene) == "c");
  EXPECT_TRUE(transform.GetPosition() == glm::vec3(7.0f, 8.0f, 9.0f));
}

// Dropping an entity back where it was is not something to undo.
WIESEL_TEST(MoveThatChangesNothingMakesNoUndoStep) {
  Scene scene;
  Entity a = scene.CreateEntity("a");
  Entity b = scene.CreateEntity("b");
  Entity c = scene.CreateEntity("c");

  HierarchySpot before = HierarchySpot::Of(b);
  // Between a and c already.
  scene.PlaceEntity(b.handle(), c.handle(), EntityPlacement::Before);
  EXPECT_TRUE(HierarchyMoveCommand::ForMove(b, before) == nullptr);
  scene.PlaceEntity(b.handle(), a.handle(), EntityPlacement::After);
  EXPECT_TRUE(HierarchyMoveCommand::ForMove(b, before) == nullptr);

  scene.PlaceEntity(b.handle(), c.handle(), EntityPlacement::After);
  auto command = HierarchyMoveCommand::ForMove(b, before);
  EXPECT_TRUE(command != nullptr);
  if (command) {
    EXPECT_TRUE(command->GetDescription() == "Move b");
  }
}

// --- Deleting and bringing back ---
//
// What undoing a delete and redoing a create both do.

namespace {

std::string ChildNames(Scene& scene, entt::entity parent) {
  std::string names;
  Entity current{parent, &scene};
  if (current.child_handles()) {
    for (entt::entity handle : *current.child_handles()) {
      names += Entity{handle, &scene}.GetName();
    }
  }
  return names;
}

}  // namespace

WIESEL_TEST(DeletedRootComesBackBetweenItsNeighbors) {
  Scene scene;
  Entity a = scene.CreateEntity("a");
  Entity middle = scene.CreateEntity("m");
  Entity kid = scene.CreateEntity("k");
  Entity c = scene.CreateEntity("c");
  scene.LinkEntities(middle.handle(), kid.handle());
  urkern::UUID middle_id = middle.GetUUID();
  urkern::UUID kid_id = kid.GetUUID();

  DeletedEntity deleted = DeletedEntity::Take(middle);
  EXPECT_TRUE(RootNames(scene) == "ac");
  EXPECT_TRUE(scene.FindEntityByUUID(kid_id) == entt::null);

  Entity restored = deleted.Restore(scene);
  // Not at the end, where a new entity lands.
  EXPECT_TRUE(RootNames(scene) == "amc");
  // The same entities, children included.
  EXPECT_TRUE(restored.GetUUID() == middle_id);
  EXPECT_TRUE(ChildNames(scene, restored.handle()) == "k");
  EXPECT_TRUE(scene.FindEntityByUUID(kid_id) != entt::null);
}

WIESEL_TEST(DeletedChildComesBackInItsSlot) {
  Scene scene;
  Entity parent = scene.CreateEntity("p");
  parent.GetComponent<TransformComponent>().SetPosition({10.0f, 0.0f, -4.0f});
  Entity x = scene.CreateEntity("x");
  Entity y = scene.CreateEntity("y");
  Entity z = scene.CreateEntity("z");
  for (Entity child : {x, y, z}) {
    scene.LinkEntities(parent.handle(), child.handle(), false);
  }
  auto& transform = y.GetComponent<TransformComponent>();
  transform.SetPosition({1.0f, 2.0f, 3.0f});
  transform.SetRotation({0.0f, 90.0f, 0.0f});
  transform.SetScale({2.0f, 2.0f, 2.0f});

  DeletedEntity deleted = DeletedEntity::Take(y);
  EXPECT_TRUE(ChildNames(scene, parent.handle()) == "xz");

  Entity restored = deleted.Restore(scene);
  EXPECT_TRUE(ChildNames(scene, parent.handle()) == "xyz");
  EXPECT_TRUE(restored.GetParent() == Entity(parent.handle(), &scene));
  // Still relative to the parent, not shifted by it a second time.
  auto& back = restored.GetComponent<TransformComponent>();
  EXPECT_TRUE(back.GetPosition() == glm::vec3(1.0f, 2.0f, 3.0f));
  EXPECT_TRUE(back.GetRotation() == glm::vec3(0.0f, 90.0f, 0.0f));
  EXPECT_TRUE(back.GetScale() == glm::vec3(2.0f, 2.0f, 2.0f));
}

// The first and the last have a neighbor on one side only.
WIESEL_TEST(DeletedEntityAtAnEndComesBackAtThatEnd) {
  Scene scene;
  Entity a = scene.CreateEntity("a");
  Entity b = scene.CreateEntity("b");
  Entity c = scene.CreateEntity("c");

  DeletedEntity::Take(a).Restore(scene);
  EXPECT_TRUE(RootNames(scene) == "abc");
  DeletedEntity::Take(Entity{scene.FindEntityByName("c"), &scene})
      .Restore(scene);
  EXPECT_TRUE(RootNames(scene) == "abc");
}

// Outside strict undo order the parent can be gone. The entity still comes
// back, on the root level.
WIESEL_TEST(DeletedEntityWithoutItsParentComesBackAsARoot) {
  Scene scene;
  Entity parent = scene.CreateEntity("p");
  Entity child = scene.CreateEntity("c");
  Entity other = scene.CreateEntity("o");
  scene.LinkEntities(parent.handle(), child.handle());

  DeletedEntity deleted = DeletedEntity::Take(child);
  scene.RemoveEntity(parent.handle());
  scene.ProcessDestroyQueue();

  Entity restored = deleted.Restore(scene);
  EXPECT_TRUE(static_cast<bool>(restored));
  EXPECT_TRUE(!restored.GetParent());
  EXPECT_TRUE(RootNames(scene) == "oc");
}

// A command that never deleted anything has nothing to bring back.
WIESEL_TEST(RestoringNothingMakesNoEntity) {
  Scene scene;
  DeletedEntity nothing;
  EXPECT_TRUE(!nothing.Restore(scene));
  EXPECT_TRUE(scene.GetSceneHierarchy().empty());
}

// --- Whole sequences ---
//
// Every step names its entity by id, so it still finds it after another step
// deleted and restored it under a new handle. These drive the real commands
// through the stack and compare the saved scene at every index, going back
// and forth: undo and redo have to land on exactly the state that was there.

namespace {

Scene* s_undo_scene = nullptr;

// Points the commands at one scene for as long as it lives. They would look
// their scene up through the engine, which tests do not start.
struct UndoScene {
  UndoScene() {
    s_undo_scene = &scene;
    SetSceneResolver([](SceneHandle) { return s_undo_scene; });
  }

  ~UndoScene() {
    SetSceneResolver(nullptr);
    s_undo_scene = nullptr;
  }

  Scene scene;
};

Entity Find(Scene& scene, const char* name) {
  return Entity{scene.FindEntityByName(name), &scene};
}

// Runs steps the way the editor does: the change, then its command, then the
// flush between frames. Remembers the saved scene after each.
struct Recorder {
  explicit Recorder(Scene& scene) : scene(scene) {
    states.push_back(scene_serializer::SerializeToString(scene));
  }

  void Push(std::unique_ptr<IEditorCommand> command) {
    stack.Execute(std::move(command));
    stack.Flush();
    states.push_back(scene_serializer::SerializeToString(scene));
  }

  // The state the stack holds at `index` is states[index + 1].
  bool AtRecordedState() {
    return scene_serializer::SerializeToString(scene) ==
           states[stack.GetCurrentIndex() + 1];
  }

  void JumpTo(int index) {
    stack.JumpTo(index);
    stack.Flush();
  }

  Scene& scene;
  CommandStack stack;
  std::vector<std::string> states;
};

// What the inspector does: the widget writes the value, and the change to
// the component's saved form becomes the step.
std::unique_ptr<IEditorCommand> SetHalfExtents(Entity entity,
                                               const glm::vec3& value) {
  const ComponentType& type = *ComponentRegistry::Find<BoxColliderComponent>();
  auto before = ComponentRegistry::Serialize(entity, type);
  entity.GetComponent<BoxColliderComponent>().half_extents = value;
  return ComponentCommand::ForChange(entity, type, std::move(before));
}

// Adding or removing through the registry, recorded the same way.
std::unique_ptr<IEditorCommand> Toggle(Entity entity, const char* key) {
  const ComponentType& type = *ComponentRegistry::Find(key);
  auto before = ComponentRegistry::Serialize(entity, type);
  if (type.has(entity)) {
    type.remove(entity);
  } else {
    type.add(entity);
  }
  return ComponentCommand::ForChange(entity, type, std::move(before));
}

// What the gizmo does: writes the transform, then records the step. A step
// that merges into the one before it is not executed again, so the write has
// to come first.
std::unique_ptr<IEditorCommand> MoveTo(Entity entity,
                                       const glm::vec3& position) {
  auto& transform = entity.GetComponent<TransformComponent>();
  glm::vec3 old_position = transform.GetPosition();
  transform.SetPosition(position);
  return std::make_unique<TransformCommand>(
      entity, old_position, transform.GetRotation(), transform.GetScale(),
      position, transform.GetRotation(), transform.GetScale());
}

}  // namespace

WIESEL_TEST(UndoAndRedoLandOnTheRecordedStateAtEveryStep) {
  UndoScene fixture;
  Scene& scene = fixture.scene;
  scene.CreateEntity("ground");
  Entity shelf = scene.CreateEntity("shelf");
  shelf.GetComponent<TransformComponent>().SetPosition({4.0f, 0.0f, 2.0f});
  // Turned and scaled, so moving the box under it rewrites the box's
  // rotation and scale as well as its position.
  shelf.GetComponent<TransformComponent>().SetRotation({20.0f, 45.0f, 70.0f});
  shelf.GetComponent<TransformComponent>().SetScale({2.0f, 2.0f, 2.0f});
  Recorder recorder(scene);

  // Create a box with a child.
  Entity box = scene.CreateEntity("box");
  box.AddComponent<BoxColliderComponent>();
  Entity lid = scene.CreateEntity("lid");
  scene.LinkEntities(box.handle(), lid.handle());
  recorder.Push(std::make_unique<EntityCreateCommand>(Find(scene, "box")));

  // A step on another entity, so that no later state equals the first.
  recorder.Push(MoveTo(Find(scene, "ground"), {0.0f, -1.0f, 0.0f}));

  // Edit the box, give it another component, move it, and move it in the
  // hierarchy.
  recorder.Push(SetHalfExtents(Find(scene, "box"), {2.0f, 1.0f, 3.0f}));
  recorder.Push(Toggle(Find(scene, "box"), "RigidBody"));
  recorder.Push(Toggle(Find(scene, "box"), "BoxCollider"));
  recorder.Push(Toggle(Find(scene, "box"), "BoxCollider"));
  recorder.Push(MoveTo(Find(scene, "box"), {1.0f, 5.0f, -2.0f}));
  {
    Entity moved = Find(scene, "box");
    HierarchySpot before = HierarchySpot::Of(moved);
    scene.PlaceEntity(moved.handle(), Find(scene, "shelf").handle(),
                      EntityPlacement::LastChild);
    recorder.Push(HierarchyMoveCommand::ForMove(Find(scene, "box"), before));
  }
  recorder.Push(SetHalfExtents(Find(scene, "box"), {9.0f, 9.0f, 9.0f}));
  recorder.Push(Toggle(Find(scene, "box"), "RigidBody"));

  // Delete it. Undoing this brings it back under a new handle, which every
  // step above then has to find.
  recorder.Push(std::make_unique<EntityDeleteCommand>(Find(scene, "box")));

  // And something on another entity after that.
  recorder.Push(MoveTo(Find(scene, "shelf"), {4.0f, 3.0f, 2.0f}));

  int last = recorder.stack.GetCurrentIndex();
  EXPECT_TRUE(last == 11);
  // Neighboring states differ, or a step that did nothing could go unseen.
  for (size_t i = 0; i + 1 < recorder.states.size(); i++) {
    EXPECT_TRUE(recorder.states[i] != recorder.states[i + 1]);
  }

  // One step at a time, all the way back and all the way forward, twice. The
  // second round runs on entities the first round recreated.
  for (int round = 0; round < 2; round++) {
    for (int index = last - 1; index >= -1; index--) {
      recorder.JumpTo(index);
      EXPECT_TRUE(recorder.AtRecordedState());
    }
    for (int index = 0; index <= last; index++) {
      recorder.JumpTo(index);
      EXPECT_TRUE(recorder.AtRecordedState());
    }
  }

  // And in jumps, the way the history panel does.
  for (int index : {2, 9, 0, 11, -1, 4, 1, 10, 6, 3, -1, 11}) {
    recorder.JumpTo(index);
    EXPECT_TRUE(recorder.stack.GetCurrentIndex() == index);
    EXPECT_TRUE(recorder.AtRecordedState());
  }
}

// The same edit on two entities is two steps. Merged, the second entity's
// edit would be lost and redo would write its value into the first.
WIESEL_TEST(PropertyEditsOnDifferentEntitiesStaySeparate) {
  UndoScene fixture;
  Scene& scene = fixture.scene;
  Entity a = scene.CreateEntity("a");
  Entity b = scene.CreateEntity("b");
  a.AddComponent<BoxColliderComponent>();
  b.AddComponent<BoxColliderComponent>();
  Recorder recorder(scene);

  recorder.Push(SetHalfExtents(a, {2.0f, 2.0f, 2.0f}));
  recorder.Push(SetHalfExtents(b, {3.0f, 3.0f, 3.0f}));
  EXPECT_TRUE(recorder.stack.GetCurrentIndex() == 1);

  recorder.JumpTo(0);
  EXPECT_TRUE(a.GetComponent<BoxColliderComponent>().half_extents.x == 2.0f);
  EXPECT_TRUE(b.GetComponent<BoxColliderComponent>().half_extents.x == 0.5f);
  EXPECT_TRUE(recorder.AtRecordedState());

  // Two edits of one value are two steps as well.
  recorder.JumpTo(1);
  recorder.Push(SetHalfExtents(b, {4.0f, 4.0f, 4.0f}));
  EXPECT_TRUE(recorder.stack.GetCurrentIndex() == 2);
  recorder.JumpTo(1);
  EXPECT_TRUE(b.GetComponent<BoxColliderComponent>().half_extents.x == 3.0f);
}

// A gizmo drag is one command per frame, which is what merging is for.
WIESEL_TEST(TransformStepsMergePerEntityOnly) {
  UndoScene fixture;
  Scene& scene = fixture.scene;
  Entity a = scene.CreateEntity("a");
  Entity b = scene.CreateEntity("b");
  Recorder recorder(scene);

  recorder.Push(MoveTo(a, {1.0f, 0.0f, 0.0f}));
  recorder.Push(MoveTo(a, {2.0f, 0.0f, 0.0f}));
  recorder.Push(MoveTo(a, {3.0f, 0.0f, 0.0f}));
  EXPECT_TRUE(recorder.stack.GetCurrentIndex() == 0);

  recorder.Push(MoveTo(b, {5.0f, 0.0f, 0.0f}));
  EXPECT_TRUE(recorder.stack.GetCurrentIndex() == 1);

  // One undo takes the whole drag back, and only that entity's.
  recorder.JumpTo(0);
  EXPECT_TRUE(b.GetComponent<TransformComponent>().GetPosition().x == 0.0f);
  EXPECT_TRUE(a.GetComponent<TransformComponent>().GetPosition().x == 3.0f);
  recorder.JumpTo(-1);
  EXPECT_TRUE(a.GetComponent<TransformComponent>().GetPosition().x == 0.0f);
}

// A step that merges into the current one is still a new edit, so what could
// be redone before it no longer can.
WIESEL_TEST(MergedStepEndsTheRedoBranchToo) {
  UndoScene fixture;
  Scene& scene = fixture.scene;
  Entity a = scene.CreateEntity("a");
  a.AddComponent<BoxColliderComponent>();
  Recorder recorder(scene);

  recorder.Push(MoveTo(a, {1.0f, 0.0f, 0.0f}));
  recorder.Push(SetHalfExtents(a, {2.0f, 2.0f, 2.0f}));
  recorder.JumpTo(0);
  EXPECT_TRUE(recorder.stack.CanRedo());

  recorder.stack.Execute(MoveTo(a, {7.0f, 0.0f, 0.0f}));
  recorder.stack.Flush();
  EXPECT_TRUE(recorder.stack.GetCurrentIndex() == 0);
  EXPECT_TRUE(!recorder.stack.CanRedo());
  EXPECT_TRUE(recorder.stack.GetHistory().size() == 1);
  EXPECT_TRUE(a.GetComponent<BoxColliderComponent>().half_extents.x == 0.5f);
}

// A step holds what the component saved as, so undoing an edit brings the
// component back with its old values even if something removed it without a
// step of its own. A step on an entity that is gone does nothing.
WIESEL_TEST(StepRebuildsAMissingComponentAndSkipsAMissingEntity) {
  UndoScene fixture;
  Scene& scene = fixture.scene;
  Entity a = scene.CreateEntity("a");
  a.AddComponent<BoxColliderComponent>();
  Recorder recorder(scene);
  recorder.Push(SetHalfExtents(a, {2.0f, 2.0f, 2.0f}));
  recorder.Push(MoveTo(a, {1.0f, 0.0f, 0.0f}));

  a.RemoveComponent<BoxColliderComponent>();
  recorder.JumpTo(-1);
  EXPECT_TRUE(a.HasComponent<BoxColliderComponent>());
  EXPECT_TRUE(a.GetComponent<BoxColliderComponent>().half_extents.x == 0.5f);
  EXPECT_TRUE(a.GetComponent<TransformComponent>().GetPosition().x == 0.0f);

  scene.RemoveEntity(a.handle());
  scene.ProcessDestroyQueue();
  recorder.JumpTo(1);
  EXPECT_TRUE(scene.GetSceneHierarchy().empty());
}

// --- Every component, through the registry ---

namespace {

// Changes every number and flag in a saved form, the same way each time.
void Perturb(nlohmann::json& value) {
  if (value.is_structured()) {
    for (auto& element : value) {
      Perturb(element);
    }
  } else if (value.is_boolean()) {
    value = !value.get<bool>();
  } else if (value.is_number_integer()) {
    value = value.get<int64_t>() + 1;
  } else if (value.is_number_float()) {
    value = value.get<double>() * 0.5 + 0.25;
  }
}

}  // namespace

// Add, edit and remove, for each component the registry has, with nothing in
// the test that names one. A component registered tomorrow is covered too.
WIESEL_TEST(EveryComponentUndoesAndRedoesThroughTheRegistry) {
  for (const ComponentType& type : ComponentRegistry::All()) {
    // Scripts need the script engine, which tests do not start.
    if (type.key == "Behaviors") {
      continue;
    }
    UndoScene fixture;
    Scene& scene = fixture.scene;
    scene.CreateEntity("other");
    Entity entity = scene.CreateEntity("entity");
    Recorder recorder(scene);

    if (!type.always_present) {
      recorder.Push(Toggle(entity, type.key.c_str()));
    }
    {
      auto before = ComponentRegistry::Serialize(entity, type);
      nlohmann::json changed = *before;
      Perturb(changed);
      ComponentRegistry::Restore(entity, type, changed, &scene);
      if (auto edit = ComponentCommand::ForChange(entity, type, before)) {
        recorder.Push(std::move(edit));
      }
    }
    if (!type.always_present) {
      recorder.Push(Toggle(entity, type.key.c_str()));
    }

    int last = recorder.stack.GetCurrentIndex();
    // Added and removed at least, so the loops below have steps to walk.
    if (!type.always_present && last < 1) {
      test::Fail(WIESEL_LOCATION, type.key + " recorded no add and remove");
    }
    bool exact = true;
    for (int round = 0; round < 2; round++) {
      for (int index = last - 1; index >= -1; index--) {
        recorder.JumpTo(index);
        exact = exact && recorder.AtRecordedState();
      }
      for (int index = 0; index <= last; index++) {
        recorder.JumpTo(index);
        exact = exact && recorder.AtRecordedState();
      }
    }
    if (!exact) {
      test::Fail(WIESEL_LOCATION, type.key + " did not undo and redo exactly");
    }
  }
}

WIESEL_TEST(ComponentStepsSayWhatTheyDid) {
  UndoScene fixture;
  Scene& scene = fixture.scene;
  Entity entity = scene.CreateEntity("entity");

  auto add = Toggle(entity, "BoxCollider");
  EXPECT_TRUE(add->GetDescription() == "Add BoxCollider");
  auto edit = SetHalfExtents(entity, {2.0f, 2.0f, 2.0f});
  EXPECT_TRUE(edit->GetDescription() == "Edit BoxCollider: half_extents");
  auto remove = Toggle(entity, "BoxCollider");
  EXPECT_TRUE(remove->GetDescription() == "Remove BoxCollider");

  // Writing the value it already has is not a step.
  Toggle(entity, "BoxCollider");
  glm::vec3 same = entity.GetComponent<BoxColliderComponent>().half_extents;
  EXPECT_TRUE(SetHalfExtents(entity, same) == nullptr);
}

// The name is the Tag component, so renaming is undone like any other edit.
WIESEL_TEST(RenameIsAnUndoStep) {
  UndoScene fixture;
  Scene& scene = fixture.scene;
  Entity entity = scene.CreateEntity("before");
  Recorder recorder(scene);

  const ComponentType& tag = *ComponentRegistry::Find<TagComponent>();
  auto before = ComponentRegistry::Serialize(entity, tag);
  entity.GetComponent<TagComponent>().name = "after";
  entity.GetComponent<TagComponent>().AddTag("enemy");
  recorder.Push(ComponentCommand::ForChange(entity, tag, std::move(before)));

  recorder.JumpTo(-1);
  EXPECT_TRUE(entity.GetName() == "before");
  EXPECT_TRUE(entity.GetComponent<TagComponent>().tags.empty());
  EXPECT_TRUE(recorder.AtRecordedState());
  recorder.JumpTo(0);
  EXPECT_TRUE(entity.GetName() == "after");
  EXPECT_TRUE(recorder.AtRecordedState());
}

// Some components point at another entity by handle. Deleting that entity
// and undoing gives it a new handle, and whoever pointed at it has to point at
// it again: the saved scene would otherwise have lost the link.
WIESEL_TEST(LinksIntoADeletedEntityComeBackWithIt) {
  UndoScene fixture;
  Scene& scene = fixture.scene;
  Entity left = scene.CreateEntity("left");
  Entity right = scene.CreateEntity("right");
  left.AddComponent<NavigableComponent>().nav_right = right.handle();
  right.AddComponent<NavigableComponent>().nav_left = left.handle();

  Entity rig = scene.CreateEntity("rig");
  Entity bone = scene.CreateEntity("bone");
  scene.LinkEntities(rig.handle(), bone.handle());
  Entity body = scene.CreateEntity("body");
  body.AddComponent<SkinnedMeshRendererComponent>().skeleton_root =
      rig.handle();

  Entity camera = scene.CreateEntity("camera");
  Entity canvas = scene.CreateEntity("canvas");
  canvas.AddComponent<CanvasComponent>().camera_entity = camera.handle();
  // Pointing at a child of what gets deleted counts as well.
  canvas.AddComponent<NavigableComponent>().nav_up = bone.handle();

  Recorder recorder(scene);
  recorder.Push(std::make_unique<EntityDeleteCommand>(Find(scene, "right")));
  recorder.Push(std::make_unique<EntityDeleteCommand>(Find(scene, "rig")));
  recorder.Push(std::make_unique<EntityDeleteCommand>(Find(scene, "camera")));

  for (int round = 0; round < 2; round++) {
    for (int index : {1, 0, -1, 0, 1, 2}) {
      recorder.JumpTo(index);
      EXPECT_TRUE(recorder.AtRecordedState());
    }
  }

  // Not only in what is saved: the live links name the restored entities.
  recorder.JumpTo(-1);
  EXPECT_TRUE(
      Find(scene, "left").GetComponent<NavigableComponent>().nav_right ==
      scene.FindEntityByName("right"));
  EXPECT_TRUE(
      Find(scene, "right").GetComponent<NavigableComponent>().nav_left ==
      scene.FindEntityByName("left"));
  EXPECT_TRUE(Find(scene, "body")
                  .GetComponent<SkinnedMeshRendererComponent>()
                  .skeleton_root == scene.FindEntityByName("rig"));
  EXPECT_TRUE(
      Find(scene, "canvas").GetComponent<CanvasComponent>().camera_entity ==
      scene.FindEntityByName("camera"));
  EXPECT_TRUE(Find(scene, "canvas").GetComponent<NavigableComponent>().nav_up ==
              scene.FindEntityByName("bone"));
}

// --- Recording inspector edits ---
//
// The inspector hands each component's widgets to the recorder as `draw`.
// A frame here is one Observe per component and then one Commit.

WIESEL_TEST(DragOverSeveralFramesIsOneStep) {
  UndoScene fixture;
  Scene& scene = fixture.scene;
  Entity entity = scene.CreateEntity("entity");
  entity.AddComponent<BoxColliderComponent>();
  const ComponentType& box = *ComponentRegistry::Find<BoxColliderComponent>();
  CommandStack stack;
  ComponentEditRecorder recorder;

  // A frame where the widgets change nothing opens nothing.
  recorder.Observe(stack, entity, box, [] {});
  recorder.Commit(true);
  stack.Flush();
  EXPECT_TRUE(!recorder.HasOpenEdit());
  EXPECT_TRUE(stack.GetHistory().empty());

  // Three frames of a drag: the widget is held, so nothing is recorded yet.
  for (float value : {1.0f, 2.0f, 3.0f}) {
    recorder.Observe(stack, entity, box, [&] {
      entity.GetComponent<BoxColliderComponent>().half_extents.x = value;
    });
    recorder.Commit(false);
    stack.Flush();
    EXPECT_TRUE(recorder.HasOpenEdit());
    EXPECT_TRUE(stack.GetHistory().empty());
  }

  // Released: one step, from before the first frame to after the last.
  recorder.Observe(stack, entity, box, [] {});
  recorder.Commit(true);
  stack.Flush();
  EXPECT_TRUE(!recorder.HasOpenEdit());
  EXPECT_TRUE(stack.GetHistory().size() == 1);
  stack.Undo();
  stack.Flush();
  EXPECT_TRUE(entity.GetComponent<BoxColliderComponent>().half_extents.x ==
              0.5f);
  stack.Redo();
  stack.Flush();
  EXPECT_TRUE(entity.GetComponent<BoxColliderComponent>().half_extents.x ==
              3.0f);
}

WIESEL_TEST(AddingAndRemovingThroughWidgetsAreSteps) {
  UndoScene fixture;
  Scene& scene = fixture.scene;
  Entity entity = scene.CreateEntity("entity");
  const ComponentType& box = *ComponentRegistry::Find<BoxColliderComponent>();
  CommandStack stack;
  ComponentEditRecorder recorder;

  // The add menu's item, and later the section's close button.
  recorder.Observe(stack, entity, box,
                   [&] { entity.AddComponent<BoxColliderComponent>(); });
  recorder.Commit(true);
  stack.Flush();
  recorder.Observe(stack, entity, box,
                   [&] { entity.RemoveComponent<BoxColliderComponent>(); });
  recorder.Commit(true);
  stack.Flush();

  EXPECT_TRUE(stack.GetHistory().size() == 2);
  EXPECT_TRUE(stack.GetHistory()[0]->GetDescription() == "Add BoxCollider");
  EXPECT_TRUE(stack.GetHistory()[1]->GetDescription() == "Remove BoxCollider");
  stack.Undo();
  stack.Flush();
  EXPECT_TRUE(entity.HasComponent<BoxColliderComponent>());
  stack.Undo();
  stack.Flush();
  EXPECT_TRUE(!entity.HasComponent<BoxColliderComponent>());
}

// Only one widget can be held at a time, so a change somewhere else means the
// open edit is over, whatever the caller says about being idle.
WIESEL_TEST(ChangeElsewhereClosesTheOpenEdit) {
  UndoScene fixture;
  Scene& scene = fixture.scene;
  Entity first = scene.CreateEntity("first");
  Entity second = scene.CreateEntity("second");
  first.AddComponent<BoxColliderComponent>();
  second.AddComponent<BoxColliderComponent>();
  const ComponentType& box = *ComponentRegistry::Find<BoxColliderComponent>();
  const ComponentType& tag = *ComponentRegistry::Find<TagComponent>();
  CommandStack stack;
  ComponentEditRecorder recorder;

  recorder.Observe(stack, first, box, [&] {
    first.GetComponent<BoxColliderComponent>().half_extents.x = 2.0f;
  });
  // Another component of the same entity.
  recorder.Observe(stack, first, tag, [&] {
    first.GetComponent<TagComponent>().name = "renamed";
  });
  // The same component on another entity.
  recorder.Observe(stack, second, box, [&] {
    second.GetComponent<BoxColliderComponent>().half_extents.x = 4.0f;
  });
  recorder.Commit(true);
  stack.Flush();

  EXPECT_TRUE(stack.GetHistory().size() == 3);
  stack.JumpTo(-1);
  stack.Flush();
  EXPECT_TRUE(first.GetComponent<BoxColliderComponent>().half_extents.x ==
              0.5f);
  EXPECT_TRUE(first.GetName() == "first");
  EXPECT_TRUE(second.GetComponent<BoxColliderComponent>().half_extents.x ==
              0.5f);
}

// A change made between two Observe calls, by the gizmo or by the game, is
// not the inspector's and is not recorded by it.
WIESEL_TEST(ChangeOutsideTheWidgetsIsNotRecorded) {
  UndoScene fixture;
  Scene& scene = fixture.scene;
  Entity entity = scene.CreateEntity("entity");
  entity.AddComponent<BoxColliderComponent>();
  const ComponentType& box = *ComponentRegistry::Find<BoxColliderComponent>();
  CommandStack stack;
  ComponentEditRecorder recorder;

  recorder.Observe(stack, entity, box, [] {});
  entity.GetComponent<BoxColliderComponent>().half_extents.x = 7.0f;
  recorder.Observe(stack, entity, box, [] {});
  recorder.Commit(true);
  stack.Flush();
  EXPECT_TRUE(stack.GetHistory().empty());
}
