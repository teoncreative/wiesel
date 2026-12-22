//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "w_undo.h"

#include <algorithm>
#include <unordered_set>

#include "scene/w_entity.h"
#include "scene/w_prefab.h"
#include "scene/w_scene_manager.h"
#include "util/w_logger.h"
#include "w_engine.h"

namespace wiesel::editor {

// --- CommandStack ---

void CommandStack::Execute(std::unique_ptr<IEditorCommand> cmd) {
  pending_.push_back({PendingAction::Execute, std::move(cmd)});
}

void CommandStack::Undo() {
  pending_.push_back({PendingAction::Undo, nullptr});
}

void CommandStack::Redo() {
  pending_.push_back({PendingAction::Redo, nullptr});
}

void CommandStack::JumpTo(int index) {
  int last = static_cast<int>(history_.size()) - 1;
  int target = std::clamp(index, -1, last);
  for (int step = current_; step > target; --step) {
    Undo();
  }
  for (int step = current_; step < target; ++step) {
    Redo();
  }
}

void CommandStack::Flush() {
  if (pending_.empty()) {
    return;
  }

  // Move to local to avoid issues if commands trigger more pending entries
  std::vector<PendingEntry> batch;
  batch.swap(pending_);

  for (auto& entry : batch) {
    switch (entry.action) {
      case PendingAction::Execute:
        DoExecute(std::move(entry.cmd));
        break;
      case PendingAction::Undo:
        DoUndo();
        break;
      case PendingAction::Redo:
        DoRedo();
        break;
    }
  }
}

void CommandStack::DoExecute(std::unique_ptr<IEditorCommand> cmd) {
  // A new step ends the redo branch, also when it only extends the current
  // step: what could be redone was recorded against a state that is gone.
  int erase_start = current_ + 1;
  if (erase_start >= 0 && erase_start < static_cast<int>(history_.size())) {
    history_.erase(history_.begin() + erase_start, history_.end());
  }

  // Try merging with the current command
  if (current_ >= 0 && current_ < static_cast<int>(history_.size())) {
    if (history_[current_]->MergeWith(*cmd)) {
      return;
    }
  }

  cmd->Execute();

  history_.push_back(std::move(cmd));
  current_ = static_cast<int>(history_.size()) - 1;
}

void CommandStack::DoUndo() {
  if (!CanUndo()) {
    return;
  }
  history_[current_]->Undo();
  current_--;
}

void CommandStack::DoRedo() {
  if (!CanRedo()) {
    return;
  }
  current_++;
  history_[current_]->Execute();
}

void CommandStack::Clear() {
  history_.clear();
  pending_.clear();
  current_ = -1;
}

IEditorCommand* CommandStack::GetCurrent() const {
  if (current_ >= 0 && current_ < static_cast<int>(history_.size())) {
    return history_[current_].get();
  }
  return nullptr;
}

// --- EntityTarget ---

namespace {

Scene* ResolveThroughEngine(SceneHandle handle) {
  return handle.Resolve();
}

SceneResolver s_scene_resolver = ResolveThroughEngine;

}  // namespace

void SetSceneResolver(SceneResolver resolver) {
  s_scene_resolver = resolver ? resolver : ResolveThroughEngine;
}

Scene* ResolveScene(SceneHandle handle) {
  return s_scene_resolver(handle);
}

EntityTarget::EntityTarget(Entity entity) {
  if (entity) {
    scene = entity.GetSceneHandle();
    id = entity.GetUUID();
  }
}

Entity EntityTarget::Resolve() const {
  Scene* found_scene = ResolveScene(scene);
  if (!found_scene) {
    return Entity{};
  }
  entt::entity handle = found_scene->FindEntityByUUID(id);
  return handle != entt::null ? Entity{handle, found_scene} : Entity{};
}

// --- ComponentCommand ---

std::unique_ptr<ComponentCommand> ComponentCommand::ForChange(
    Entity entity, const ComponentType& type,
    std::optional<nlohmann::json> before) {
  std::optional<nlohmann::json> after =
      ComponentRegistry::Serialize(entity, type);
  if (after == before) {
    return nullptr;
  }

  auto command = std::make_unique<ComponentCommand>();
  command->target_ = EntityTarget(entity);
  command->type_ = &type;
  if (!before) {
    command->description_ = "Add " + type.key;
  } else if (!after) {
    command->description_ = "Remove " + type.key;
  } else {
    // Named after what changed, when that is one or two of its values.
    std::vector<std::string> changed;
    if (before->is_object() && after->is_object()) {
      for (auto it = after->begin(); it != after->end(); ++it) {
        auto old = before->find(it.key());
        if (old == before->end() || *old != *it) {
          changed.push_back(it.key());
        }
      }
      for (auto it = before->begin(); it != before->end(); ++it) {
        if (!after->contains(it.key())) {
          changed.push_back(it.key());
        }
      }
    }
    command->description_ = "Edit " + type.key;
    if (!changed.empty() && changed.size() <= 2) {
      command->description_ += ": " + changed[0];
      if (changed.size() == 2) {
        command->description_ += ", " + changed[1];
      }
    }
  }
  command->before_ = std::move(before);
  command->after_ = std::move(after);
  return command;
}

// TOCHECK: a rebuild takes down and recreates what the component owns, a
// camera's resources or a mesh renderer's descriptors, the way removing and
// adding it in the inspector does. That has not run on a GPU.
void ComponentCommand::Apply(const std::optional<nlohmann::json>& saved) {
  if (Entity entity = target_.Resolve()) {
    ComponentRegistry::Restore(entity, *type_, saved, entity.GetScene());
  }
}

void ComponentCommand::Execute() {
  if (first_execute_) {
    first_execute_ = false;
    return;
  }
  Apply(after_);
}

void ComponentCommand::Undo() {
  Apply(before_);
}

// --- ComponentEditRecorder ---

void ComponentEditRecorder::Observe(CommandStack& stack, Entity entity,
                                    const ComponentType& type,
                                    const std::function<void()>& draw) {
  std::optional<nlohmann::json> before =
      ComponentRegistry::Serialize(entity, type);
  draw();
  if (ComponentRegistry::Serialize(entity, type) == before) {
    return;
  }
  EntityTarget target(entity);
  if (open_.type == &type && open_.target == target) {
    // The same edit, a frame further on.
    return;
  }
  // Another component changed while one edit was open: that one is over.
  Record();
  open_ = {target, &type, std::move(before), &stack};
}

void ComponentEditRecorder::Commit(bool idle) {
  if (idle) {
    Record();
  }
}

void ComponentEditRecorder::Record() {
  OpenEdit edit = std::move(open_);
  open_ = {};
  if (!edit.type) {
    return;
  }
  Entity entity = edit.target.Resolve();
  if (!entity) {
    return;
  }
  if (auto command = ComponentCommand::ForChange(entity, *edit.type,
                                                 std::move(edit.before))) {
    edit.stack->Execute(std::move(command));
  }
}

// --- TransformCommand ---

TransformCommand::TransformCommand(Entity entity, glm::vec3 old_pos,
                                   glm::vec3 old_rot, glm::vec3 old_scale,
                                   glm::vec3 new_pos, glm::vec3 new_rot,
                                   glm::vec3 new_scale)
    : target_(entity),
      name_(entity ? entity.GetName() : std::string()),
      old_pos_(old_pos),
      old_rot_(old_rot),
      old_scale_(old_scale),
      new_pos_(new_pos),
      new_rot_(new_rot),
      new_scale_(new_scale) {}

void TransformCommand::Apply(const glm::vec3& position,
                             const glm::vec3& rotation,
                             const glm::vec3& scale) {
  Entity entity = target_.Resolve();
  if (!entity) {
    return;
  }
  auto& transform = entity.GetComponent<TransformComponent>();
  transform.SetPosition(position);
  transform.SetRotation(rotation);
  transform.SetScale(scale);
}

void TransformCommand::Execute() {
  Apply(new_pos_, new_rot_, new_scale_);
}

void TransformCommand::Undo() {
  Apply(old_pos_, old_rot_, old_scale_);
}

std::string TransformCommand::GetDescription() const {
  return name_.empty() ? "Transform" : "Transform " + name_;
}

bool TransformCommand::MergeWith(const IEditorCommand& other) {
  auto* o = dynamic_cast<const TransformCommand*>(&other);
  if (!o || !(o->target_ == target_)) {
    return false;
  }
  new_pos_ = o->new_pos_;
  new_rot_ = o->new_rot_;
  new_scale_ = o->new_scale_;
  return true;
}

// --- HierarchySpot ---

HierarchySpot HierarchySpot::Of(Entity entity) {
  Scene* scene = entity.GetScene();
  EntityPlace place = scene->GetEntityPlace(entity.handle());
  auto id_of = [scene](entt::entity handle) {
    return handle != entt::null ? scene->GetComponent<IdComponent>(handle).Id
                                : urkern::UUID();
  };

  HierarchySpot spot;
  spot.scene = scene->GetHandle();
  spot.parent = id_of(place.parent);
  spot.previous = id_of(place.previous);
  spot.next = id_of(place.next);
  auto& transform = scene->GetComponent<TransformComponent>(entity.handle());
  spot.position = transform.GetPosition();
  spot.rotation = transform.GetRotation();
  spot.scale = transform.GetScale();
  return spot;
}

bool HierarchySpot::SamePlace(const HierarchySpot& other) const {
  return scene == other.scene && parent == other.parent &&
         previous == other.previous && next == other.next;
}

bool HierarchySpot::Restore(Scene& scene, entt::entity entity) const {
  EntityPlace place;
  place.parent = scene.FindEntityByUUID(parent);
  place.previous = scene.FindEntityByUUID(previous);
  place.next = scene.FindEntityByUUID(next);
  if (!scene.PlaceEntity(entity, place)) {
    return false;
  }

  // Reparenting converts the local transform on the way. Going back and forth
  // must not let that drift, so the values it had here are put back as they
  // were.
  auto& transform = scene.GetComponent<TransformComponent>(entity);
  transform.SetPosition(position);
  transform.SetRotation(rotation);
  transform.SetScale(scale);
  return true;
}

// --- DeletedEntity ---

DeletedEntity DeletedEntity::Take(Entity entity) {
  Scene* scene = entity.GetScene();
  // An Entity reads its links when it is made, and this one may be older
  // than its children.
  Entity current{entity.handle(), scene};

  DeletedEntity taken;
  taken.spot = HierarchySpot::Of(current);
  taken.tree = Prefab::SerializeEntityTree(current);

  // Whatever points into the tree from outside it.
  entt::registry& registry = scene->GetRegistry();
  std::unordered_set<entt::entity> removed;
  std::vector<entt::entity> open = {current.handle()};
  while (!open.empty()) {
    entt::entity handle = open.back();
    open.pop_back();
    removed.insert(handle);
    if (const TreeComponent* tree = registry.try_get<TreeComponent>(handle)) {
      open.insert(open.end(), tree->children.begin(), tree->children.end());
    }
  }
  for (entt::entity owner : scene->GetSceneHierarchy()) {
    if (removed.contains(owner)) {
      continue;
    }
    ForEachEntityLink(
        registry, owner, [&](EntityLinkSlot slot, entt::entity& link) {
          if (removed.contains(link)) {
            taken.inbound.push_back({registry.get<IdComponent>(owner).Id, slot,
                                     registry.get<IdComponent>(link).Id});
          }
        });
  }

  scene->RemoveEntity(current);
  scene->ProcessDestroyQueue();
  return taken;
}

Entity DeletedEntity::Restore(Scene& scene) const {
  if (!tree.is_object()) {
    return Entity{};
  }
  // The same entities come back, so whatever referred to them still does.
  Entity root = Prefab::DeserializeEntityTree(scene, tree, EntityIds::Keep);
  if (!root) {
    return root;
  }
  // Deserializing leaves it last on the root level, which is also where it
  // stays when its old place no longer exists.
  spot.Restore(scene, root.handle());

  for (const InboundLink& link : inbound) {
    entt::entity owner = scene.FindEntityByUUID(link.owner);
    entt::entity target = scene.FindEntityByUUID(link.target);
    if (owner == entt::null || target == entt::null) {
      continue;
    }
    ForEachEntityLink(scene.GetRegistry(), owner,
                      [&](EntityLinkSlot slot, entt::entity& held) {
                        if (slot == link.slot) {
                          held = target;
                        }
                      });
  }
  return Entity{root.handle(), &scene};
}

// --- EntityCreateCommand ---

EntityCreateCommand::EntityCreateCommand(Entity entity)
    : target_(entity), name_(entity ? entity.GetName() : std::string()) {}

void EntityCreateCommand::Execute() {
  if (first_execute_) {
    first_execute_ = false;
    return;
  }
  if (Scene* scene = ResolveScene(target_.scene)) {
    removed_.Restore(*scene);
  }
}

void EntityCreateCommand::Undo() {
  Entity entity = target_.Resolve();
  if (!entity) {
    return;
  }
  name_ = entity.GetName();
  removed_ = DeletedEntity::Take(entity);
}

std::string EntityCreateCommand::GetDescription() const {
  return "Create " + name_;
}

// --- EntityDeleteCommand ---

EntityDeleteCommand::EntityDeleteCommand(Entity entity)
    : target_(entity), name_(entity.GetName()) {}

void EntityDeleteCommand::Execute() {
  if (Entity entity = target_.Resolve()) {
    deleted_ = DeletedEntity::Take(entity);
  }
}

void EntityDeleteCommand::Undo() {
  if (Scene* scene = ResolveScene(target_.scene)) {
    deleted_.Restore(*scene);
  }
}

std::string EntityDeleteCommand::GetDescription() const {
  return "Delete " + name_;
}

// --- HierarchyMoveCommand ---

std::unique_ptr<HierarchyMoveCommand> HierarchyMoveCommand::ForMove(
    Entity moved, const HierarchySpot& before) {
  HierarchySpot after = HierarchySpot::Of(moved);
  if (after.SamePlace(before)) {
    return nullptr;
  }
  auto command = std::make_unique<HierarchyMoveCommand>();
  command->entity_id_ = moved.GetUUID();
  command->name_ = moved.GetName();
  command->before_ = before;
  command->after_ = after;
  return command;
}

void HierarchyMoveCommand::MoveTo(const HierarchySpot& spot) {
  Scene* scene = ResolveScene(spot.scene);
  if (!scene) {
    return;
  }
  // The entity is in one of the two scenes it moved between.
  Entity entity;
  for (SceneHandle handle : {before_.scene, after_.scene}) {
    Scene* candidate = ResolveScene(handle);
    entt::entity found =
        candidate ? candidate->FindEntityByUUID(entity_id_) : entt::null;
    if (found != entt::null) {
      entity = Entity{found, candidate};
      break;
    }
  }
  if (!entity) {
    return;
  }
  if (entity.GetScene() != scene) {
    // TOCHECK: a move between scenes has never been undone anywhere. Tests
    // cover the rest of this command, but they have one scene and no engine.
    // It also recreates the entity, and nothing points the links that other
    // entities held to it by handle (ForEachEntityLink) at the new one.
    entity = Engine::scene_manager().MoveEntityToScene(entity, scene);
    if (!entity) {
      return;
    }
  }

  spot.Restore(*scene, entity.handle());
}

void HierarchyMoveCommand::Execute() {
  if (first_execute_) {
    first_execute_ = false;
    return;
  }
  MoveTo(after_);
}

void HierarchyMoveCommand::Undo() {
  MoveTo(before_);
}

std::string HierarchyMoveCommand::GetDescription() const {
  return "Move " + name_;
}

// --- CompoundCommand ---

CompoundCommand::CompoundCommand(std::string description)
    : description_(std::move(description)) {}

void CompoundCommand::Add(std::unique_ptr<IEditorCommand> cmd) {
  commands_.push_back(std::move(cmd));
}

void CompoundCommand::Execute() {
  for (auto& cmd : commands_) {
    cmd->Execute();
  }
}

void CompoundCommand::Undo() {
  for (auto it = commands_.rbegin(); it != commands_.rend(); ++it) {
    (*it)->Undo();
  }
}

std::string CompoundCommand::GetDescription() const {
  return description_;
}

}  // namespace wiesel::editor
