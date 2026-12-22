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

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <entt/entt.hpp>
#include "scene/w_scene_handle.h"
#include <glm/glm.hpp>
#include <nlohmann/json.hpp>

#include "scene/w_component_registry.h"
#include "scene/w_entity.h"
#include "scene/w_entity_links.h"

namespace wiesel {
class Scene;
}

namespace wiesel::editor {

// Base class for all editor commands (undo/redo).
class IEditorCommand {
 public:
  virtual ~IEditorCommand() = default;
  virtual void Execute() = 0;
  virtual void Undo() = 0;
  virtual std::string GetDescription() const = 0;

  // If true, consecutive commands of the same type can be merged
  // (e.g., continuous gizmo drag collapses into one entry).
  virtual bool MergeWith(const IEditorCommand& other) { return false; }
};

// Undo/redo stack with cursor-based navigation.
class CommandStack {
 public:
  // Queue a command for execution. All commands are deferred and
  // processed between frames via Flush().
  void Execute(std::unique_ptr<IEditorCommand> cmd);

  // Queue undo/redo for deferred processing.
  void Undo();
  void Redo();

  // Queue enough undos or redos to land on `index`, where -1 means before the
  // first command. Counted here rather than at the call site: Undo and Redo
  // defer their work to Flush, so the current index does not move while a
  // caller is looping on it, and a loop that waits for it to move never ends
  // while allocating a pending entry every iteration.
  void JumpTo(int index);

  // Process all pending operations. Call once between frames.
  void Flush();

  bool CanUndo() const { return current_ >= 0; }

  bool CanRedo() const {
    return current_ < static_cast<int>(history_.size()) - 1;
  }

  void Clear();

  // Get the command at the current position (for description in toast).
  // Returns nullptr if stack is empty.
  IEditorCommand* GetCurrent() const;

  // For the history panel.
  const std::vector<std::unique_ptr<IEditorCommand>>& GetHistory() const {
    return history_;
  }

  int GetCurrentIndex() const { return current_; }

 private:
  enum class PendingAction { Execute, Undo, Redo };

  struct PendingEntry {
    PendingAction action;
    std::unique_ptr<IEditorCommand> cmd;  // only for Execute
  };

  void DoExecute(std::unique_ptr<IEditorCommand> cmd);
  void DoUndo();
  void DoRedo();

  std::vector<std::unique_ptr<IEditorCommand>> history_;
  std::vector<PendingEntry> pending_;
  int current_ = -1;
};

// --- What undo steps name things by ---

// How undo steps find a scene by its handle: the engine's scene manager,
// unless a test, which runs without the engine, points it at its own scene.
using SceneResolver = Scene* (*)(SceneHandle);
void SetSceneResolver(SceneResolver resolver);
Scene* ResolveScene(SceneHandle handle);

// An entity as an undo step names it: by scene and id. A handle stops naming
// the entity as soon as another step deletes and restores it, and an Entity
// caches pointers into the scene on top of that, so no step keeps either.
struct EntityTarget {
  SceneHandle scene;
  urkern::UUID id;

  EntityTarget() = default;
  explicit EntityTarget(Entity entity);

  // A null entity when the scene or the entity is gone.
  Entity Resolve() const;

  bool operator==(const EntityTarget& other) const {
    return scene == other.scene && id == other.id;
  }
};

// --- Built-in command types ---

// A component added, removed or edited: its saved form before and after,
// nothing on the side where the entity had none. Applying a side rebuilds the
// component from that form, the way loading a scene does, so every component
// the registry knows is undoable without code of its own.
class ComponentCommand : public IEditorCommand {
 public:
  // The undo step for a change that has already happened, `before` having
  // been taken ahead of it with ComponentRegistry::Serialize. Null when the
  // saved form is what it was.
  static std::unique_ptr<ComponentCommand> ForChange(
      Entity entity, const ComponentType& type,
      std::optional<nlohmann::json> before);

  void Execute() override;
  void Undo() override;

  std::string GetDescription() const override { return description_; }

 private:
  void Apply(const std::optional<nlohmann::json>& saved);

  EntityTarget target_;
  const ComponentType* type_ = nullptr;
  std::string description_;
  std::optional<nlohmann::json> before_;
  std::optional<nlohmann::json> after_;
  // The change was made before the command existed.
  bool first_execute_ = true;
};

// Turns what widgets do to a component into undo steps. A drag changes the
// component on every frame it lasts; that is one step, from what it saved as
// before the first of those frames to what it saves as when the drag is over.
class ComponentEditRecorder {
 public:
  // Runs `draw` and notes whether it changed what `type` saves as on
  // `entity`, which includes the component being added or removed. Compared
  // within the call, so a change made elsewhere in the frame is not seen.
  void Observe(CommandStack& stack, Entity entity, const ComponentType& type,
               const std::function<void()>& draw);

  // Records the open edit as a step when `idle`, meaning no widget is held
  // any more. Call once a frame.
  void Commit(bool idle);

  bool HasOpenEdit() const { return open_.type != nullptr; }

 private:
  struct OpenEdit {
    EntityTarget target;
    const ComponentType* type = nullptr;
    std::optional<nlohmann::json> before;
    CommandStack* stack = nullptr;
  };

  void Record();

  OpenEdit open_;
};

// Transform change (position + rotation + scale as one unit). A gizmo drag
// pushes one per frame, and those collapse into one step.
class TransformCommand : public IEditorCommand {
 public:
  TransformCommand(Entity entity, glm::vec3 old_pos, glm::vec3 old_rot,
                   glm::vec3 old_scale, glm::vec3 new_pos, glm::vec3 new_rot,
                   glm::vec3 new_scale);

  void Execute() override;
  void Undo() override;
  std::string GetDescription() const override;
  bool MergeWith(const IEditorCommand& other) override;

 private:
  void Apply(const glm::vec3& position, const glm::vec3& rotation,
             const glm::vec3& scale);

  EntityTarget target_;
  std::string name_;
  glm::vec3 old_pos_, old_rot_, old_scale_;
  glm::vec3 new_pos_, new_rot_, new_scale_;
};

// Where an entity sat in a hierarchy. By id, because handles do not survive
// the entity being deleted and restored by other undo steps in between.
struct HierarchySpot {
  SceneHandle scene;
  urkern::UUID parent;
  urkern::UUID previous;
  urkern::UUID next;
  // Local, which reparenting and a change of scene rewrite.
  glm::vec3 position{0.0f};
  glm::vec3 rotation{0.0f};
  glm::vec3 scale{1.0f};

  static HierarchySpot Of(Entity entity);
  // Whether both name the same place, whatever the transform.
  bool SamePlace(const HierarchySpot& other) const;
  // Puts `entity`, which is in `scene` already, back at this spot with the
  // transform it had there. False, changing nothing, if the hierarchy no
  // longer allows it.
  bool Restore(Scene& scene, entt::entity entity) const;
};

// An entity taken out of its scene, children and all, with what it takes to
// put it back as it was.
struct DeletedEntity {
  // A link some other entity held by handle to an entity of the tree. The
  // tree comes back under new handles, so these are pointed at it again.
  struct InboundLink {
    urkern::UUID owner;
    EntityLinkSlot slot;
    urkern::UUID target;
  };

  nlohmann::json tree;
  HierarchySpot spot;
  std::vector<InboundLink> inbound;

  // Removes `entity` from its scene and returns what restores it.
  static DeletedEntity Take(Entity entity);
  // Recreates it with the ids it had, where it sat, and returns its root. If
  // that place is gone, it comes back last on the root level.
  Entity Restore(Scene& scene) const;
};

// Entity creation. Undo deletes. Redo brings it back as it was.
class EntityCreateCommand : public IEditorCommand {
 public:
  // For an entity that has just been created.
  explicit EntityCreateCommand(Entity entity);

  void Execute() override;
  void Undo() override;
  std::string GetDescription() const override;

 private:
  EntityTarget target_;
  std::string name_;
  DeletedEntity removed_;
  // The entity was created before the command existed.
  bool first_execute_ = true;
};

// Entity deletion. Execute deletes. Undo brings it back as it was.
class EntityDeleteCommand : public IEditorCommand {
 public:
  EntityDeleteCommand(Entity entity);

  void Execute() override;
  void Undo() override;
  std::string GetDescription() const override;

 private:
  EntityTarget target_;
  std::string name_;
  DeletedEntity deleted_;
};

// An entity moved in the hierarchy: reordered, reparented, or sent to another
// scene.
class HierarchyMoveCommand : public IEditorCommand {
 public:
  // The undo step for a move that has already happened, `before` having been
  // taken ahead of it. Null when the entity is where it was.
  static std::unique_ptr<HierarchyMoveCommand> ForMove(
      Entity moved, const HierarchySpot& before);

  void Execute() override;
  void Undo() override;
  std::string GetDescription() const override;

 private:
  void MoveTo(const HierarchySpot& spot);

  // Its scene is the one of whichever spot it is at.
  urkern::UUID entity_id_;
  std::string name_;
  HierarchySpot before_;
  HierarchySpot after_;
  // The move was made before the command existed.
  bool first_execute_ = true;
};

// Groups multiple commands as one undo step.
class CompoundCommand : public IEditorCommand {
 public:
  explicit CompoundCommand(std::string description);

  void Add(std::unique_ptr<IEditorCommand> cmd);

  void Execute() override;
  void Undo() override;
  std::string GetDescription() const override;

 private:
  std::string description_;
  std::vector<std::unique_ptr<IEditorCommand>> commands_;
};

}  // namespace wiesel::editor
