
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

#include <events/w_keyevents.h>
#include <events/w_mouseevents.h>
#include "events/w_events.h"
#include "scene/w_entity.h"
#include "w_pch.h"

namespace wiesel {

std::string GetBehaviorNameFromPath(const std::string& path);
std::string GetFileNameFromPath(const std::string& path);

class IBehavior {
 public:
  IBehavior(const std::string& name, Entity entity)
      : name_(name),
        editor_name_("Script: " + name),
        entity_(entity),
        scene_(entity.GetScene()),
        internal_behavior_(true),
        enabled_(true),
        unset_(true) {}

  virtual ~IBehavior() {}

  virtual void OnUpdate(float_t delta_time);
  // After animation and before rendering. Returns whether anything ran.
  virtual bool OnLateUpdate(float_t /*delta_time*/) { return false; }
  virtual void OnEvent(Event& event);
  // The entity, its scene or this behavior is about to go. Everything is still
  // in place. Not called for one that never started, such as any behavior of a
  // scene that is only edited.
  virtual void OnDestroy() {}
  virtual bool HasStarted() const { return true; }
  // Calls OnDestroy when it is due, and only once.
  void End();

  template <typename T, typename... Args>
  T& AddComponent(Args&&... args) {
    return entity_.AddComponent<T>(args...);
  }

  template <typename T>
  WIESEL_GETTER_FN T& GetComponent() {
    return entity_.GetComponent<T>();
  }

  template <typename T>
  bool HasComponent() {
    return entity_.HasComponent<T>();
  }

  template <typename T>
  void RemoveComponent() {
    entity_.RemoveComponent<T>();
  }

  WIESEL_GETTER_FN const std::string& GetName() { return name_; }

  WIESEL_GETTER_FN const std::string& GetEditorName() { return editor_name_; }

  WIESEL_GETTER_FN bool IsInternalBehavior() const {
    return internal_behavior_;
  }

  WIESEL_GETTER_FN bool IsEnabled() const { return enabled_; }

  virtual void SetEnabled(bool enabled);

  // Physics callbacks.
  // Enter and Exit fire once per pair, Stay once per frame in between.
  virtual void OnCollisionEnter(Entity other) {}
  virtual void OnCollisionStay(Entity other) {}
  virtual void OnCollisionExit(Entity other) {}

  // The same collision, with where it happened and how hard. Fires alongside
  // OnCollisionEnter rather than instead of it, so a behavior that only cares
  // about who it hit can ignore this one.
  //
  // `normal` points away from the other entity, so it is the direction this
  // one was pushed. `impulse` is in kg m/s and is estimated before the
  // contact is solved: accurate for two bodies, low when several pile up.
  virtual void OnCollisionEnterContact(Entity other, const glm::vec3& point,
                                       const glm::vec3& normal,
                                       float impulse) {}

  virtual void OnTriggerEnter(Entity other) {}
  virtual void OnTriggerStay(Entity other) {}
  virtual void OnTriggerExit(Entity other) {}

  // Pointer events (requires InteractableComponent on the entity)
  virtual bool OnPointerClick(float x, float y) { return false; }

  virtual bool OnPointerDown(float x, float y) { return false; }

  virtual bool OnPointerUp(float x, float y) { return false; }

  virtual void OnPointerEnter() {}

  virtual void OnPointerExit() {}

  // Navigation events (requires NavigableComponent on the entity)
  virtual void OnSelect() {}

  virtual void OnDeselect() {}

  virtual bool OnSubmit() { return false; }

  virtual bool OnCancel() { return false; }

  // Network callbacks (called on ALL behaviors when events fire)
  virtual void OnClientConnected(uint64_t session_id) {}
  virtual void OnClientDisconnected(uint64_t session_id) {}
  virtual void OnConnectedToServer() {}
  virtual void OnDisconnectedFromServer() {}

  // RPCs (entity-scoped, called on behaviors of the target entity).
  // args_json is the serialized argument array or empty string if no args.
  virtual void OnServerRpc(const std::string& rpc_name,
                           const std::string& args_json) {}
  virtual void OnClientRpc(const std::string& rpc_name,
                           const std::string& args_json) {}

  // Synced variables (called when a remote sync var changes)
  virtual void OnSyncVarChanged(const std::string& var_name) {}

  WIESEL_GETTER_FN Entity entity() { return entity_; }

  WIESEL_GETTER_FN Scene* scene() { return scene_; }

  WIESEL_GETTER_FN entt::entity handle() { return entity_.handle(); }

 protected:
  std::string name_;
  std::string editor_name_;
  Entity entity_;
  Scene* scene_;
  bool internal_behavior_;
  bool enabled_;
  bool unset_;

 private:
  bool ended_ = false;
};

// todo maybe use custom entity component system with
// support for having multiple instances of the same component type?
class BehaviorsComponent : public IComponent {
 public:
  BehaviorsComponent() = default;
  // Owns its behaviors.
  BehaviorsComponent(const BehaviorsComponent&) = delete;
  BehaviorsComponent& operator=(const BehaviorsComponent&) = delete;
  BehaviorsComponent(BehaviorsComponent&&) = default;
  BehaviorsComponent& operator=(BehaviorsComponent&&) = default;

  void OnEvent(Event&);

  // Ends the behaviors. Call it before removing the component or its entity.
  void End();

  template <typename T, typename... Args>
  T& AddBehavior(Args&&... args) {
    auto behavior = std::make_unique<T>(std::forward<Args>(args)...);
    T& added = *behavior;
    behaviors_.insert_or_assign(added.GetName(), std::move(behavior));
    return added;
  }

  std::unordered_map<std::string, std::unique_ptr<IBehavior>> behaviors_;
};

}  // namespace wiesel