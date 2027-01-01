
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

#include <entt/entt.hpp>
#include <unordered_set>

#include "asset/w_asset_handle.h"
#include "scene/w_scene_handle.h"
#include "events/w_appevents.h"
#include "events/w_engineevents.h"
#include "events/w_events.h"
#include "physics/w_physics_world.h"
#include "rendering/w_camera.h"
#include "rendering/w_skybox.h"
#include "scene/w_fog.h"
#include "systems/w_system.h"
#include "ui/w_ui_event_system.h"
#include "w_pch.h"

namespace wiesel {

class Entity;
class CanvasSystem;
class MultiScene;

// Where Scene::PlaceEntity puts an entity relative to another.
enum class EntityPlacement {
  FirstChild,
  LastChild,
  Before,
  After,
};

// Where an entity sits in the hierarchy: its parent and the siblings on either
// side of it, null where there is none. Enough to put it back after a move.
struct EntityPlace {
  entt::entity parent = entt::null;
  entt::entity previous = entt::null;
  entt::entity next = entt::null;

  bool operator==(const EntityPlace&) const = default;
};

class Scene {
 public:
  Scene();
  ~Scene();

  SceneHandle GetHandle() const { return handle_; }

  const std::string& GetName() const { return name_; }

  void SetName(const std::string& name) { name_ = name; }

  // The scene asset it was loaded from, invalid for one made at runtime.
  const AssetHandle& GetAssetHandle() const { return asset_handle_; }

  void SetAssetHandle(const AssetHandle& handle) { asset_handle_ = handle; }

  Entity CreateEntity(const std::string& name = std::string());
  Entity CreateEntityWithUUID(urkern::UUID uuid,
                              const std::string& name = std::string());
  void RemoveEntity(entt::entity entity);
  entt::entity FindEntityByName(const std::string& name);
  entt::entity FindEntityByUUID(const urkern::UUID& uuid);
  std::vector<entt::entity> FindEntitiesByTag(const std::string& tag);

  // Asset dependency tracking - called during deserialization
  void RequestAsset(AssetHandle handle);
  bool AreAssetsReady() const;
  float GetAssetLoadProgress() const;

  const std::vector<AssetHandle>& GetRequestedAssets() const {
    return requested_assets_;
  }

  void ClearRequestedAssets();

  bool GetKeepAssetsLoaded() const { return keep_assets_loaded_; }

  void SetKeepAssetsLoaded(bool keep) { keep_assets_loaded_ = keep; }

  bool GetPreloadAssets() const { return preload_assets_; }

  void SetPreloadAssets(bool preload) { preload_assets_ = preload; }

  void OnUpdate(float_t delta_time);
  void OnUpdateEditor(float_t delta_time);
  void OnEvent(Event& event);

  template <typename T>
  void OnRemoveComponent(entt::entity entity, T& component) {}

  template <typename T>
  void OnAddComponent(entt::entity entity, T& component) {}

  WIESEL_GETTER_FN bool IsRunning() const { return is_running_; }

  WIESEL_GETTER_FN bool IsPaused() const { return is_paused_; }

  void SetPaused(bool paused) { is_paused_ = paused; }

  void SetSkybox(const std::shared_ptr<Skybox>& skybox) { skybox_ = skybox; }

  void SetSkyboxAsset(AssetHandle handle);

  AssetHandle GetSkyboxAsset() const { return skybox_asset_; }

  // Its own, or the default one, which is loaded when somebody asks.
  std::shared_ptr<Skybox> GetSkybox();

  // The fog in its air. Volumes of it are components.
  SceneFog& GetFog() { return fog_; }

  const SceneFog& GetFog() const { return fog_; }

  bool HasCustomSkybox() const { return skybox_ != nullptr; }

  void SetCursorSetAsset(AssetHandle handle);

  AssetHandle GetCursorSetAsset() const { return cursor_set_asset_; }

  void SetRenderResolution(glm::vec2 resolution) {
    render_resolution_ = resolution;
  }

  glm::vec2 GetRenderResolution() const { return render_resolution_; }

  // Tells every behavior that the scene is about to go. Scenes do it
  // themselves when they are destroyed.
  void EndBehaviors();

  // Gives every camera the size of its part of the game view, which is `size`
  // pixels large unless the scene has a resolution of its own.
  void FitCameras(const glm::vec2& size);

  // The size of the whole game view in pixels, which all cameras and the
  // canvases on the screen share. Until FitCameras, and always without a
  // window, it is the one the scene was saved with.
  glm::vec2 GetGameViewSize() const {
    return game_view_size_.x > 0 ? game_view_size_ : saved_view_size_;
  }

  void SetSavedViewSize(const glm::vec2& size) { saved_view_size_ = size; }

  // The same as it is shown, in the pixels input reports: the editor scales it
  // to its panel.
  glm::vec2 GetDisplaySize() const;

  void SetViewportOrigin(glm::vec2 origin) { viewport_origin_ = origin; }

  glm::vec2 GetViewportOrigin() const { return viewport_origin_; }

  void SetViewportDisplaySize(glm::vec2 size) { viewport_display_size_ = size; }

  // Set a per-camera render pipeline override.
  void SetRenderPipeline(entt::entity camera,
                         std::shared_ptr<RenderPipeline> pipeline);

  template <typename T, typename... Args>
  T& AddComponent(entt::entity handle, Args&&... args) {
    if (HasComponent<T>(handle)) {
      throw std::runtime_error("Entity already has component!");
    }
    auto& component = registry_.emplace<T>(handle, std::forward<Args>(args)...);
    OnAddComponent(handle, component);
    return component;
  }

  template <typename T>
  T& GetComponent(entt::entity handle) {
    // This function is intentionally not marked as const!
    return registry_.get<T>(handle);
  }

  bool HasEntity(entt::entity handle) const { return registry_.valid(handle); }

  template <typename T>
  bool HasComponent(entt::entity handle) const {
    return registry_.any_of<T>(handle);
  }

  template <typename T>
  void RemoveComponent(entt::entity handle) {
    if (!HasComponent<T>(handle)) {
      return;
    }
    auto& component = GetComponent<T>(handle);
    OnRemoveComponent<T>(handle, component);
    registry_.remove<T>(handle);
  }

  template <typename... Components>
  auto GetAllEntitiesWith() {
    return registry_.view<Components...>();
  }

  bool IsValid(entt::entity entity) const { return registry_.valid(entity); }

  entt::registry& GetRegistry() { return registry_; }

  PhysicsWorld& GetPhysicsWorld() { return *physics_world_; }

  UIEventSystem& GetUIEventSystem() { return ui_event_system_; }

  /*
   * Returns the scene hierarchy. This is used by the editor.
   */
  std::vector<entt::entity>& GetSceneHierarchy() { return scene_hierarchy_; }

  // Puts `child` under `parent`. It stays where it is in the world, its
  // local transform being rewritten for the new parent, unless
  // `convert_to_local` is off: then its local values are kept as they are,
  // for a caller that already has them relative to the parent.
  void LinkEntities(entt::entity parent, entt::entity child,
                    bool convert_to_local = true);
  // Takes `child` off its parent, leaving it where it is in the world.
  void UnlinkEntities(entt::entity parent, entt::entity child);

  // An entity's world matrix from the transforms as they are now. The one a
  // TransformComponent holds is from the last transform update, and stale
  // for anything made or moved since.
  glm::mat4 GetWorldMatrix(entt::entity entity) const;
  // Gives the entity the local transform that puts it at `world` under the
  // parent it has. A parent that is rotated and scaled unevenly shears its
  // children, which no local transform can undo: the entity then ends up as
  // close as position, rotation and scale get.
  void SetWorldMatrix(entt::entity entity, const glm::mat4& world);

  // Moves `entity` in the hierarchy: under `anchor` as its first or last
  // child, or next to `anchor` under whatever parent that has, which for a
  // root is none. Returns false, changing nothing, when that would put the
  // entity inside itself.
  bool PlaceEntity(entt::entity entity, entt::entity anchor,
                   EntityPlacement placement);

  EntityPlace GetEntityPlace(entt::entity entity) const;
  // Puts `entity` back at a place taken earlier: next to the sibling it
  // names, else under its parent, else out at the root level.
  bool PlaceEntity(entt::entity entity, const EntityPlace& place);

  // Instantiate a Model asset as an entity hierarchy.
  // Creates entities for each node, adds MeshRenderer/SkinnedMeshRenderer
  // on mesh nodes. Returns the root entity.
  Entity InstantiateModel(AssetHandle model_handle,
                          const std::string& name = "");

  void ProcessDestroyQueue();

  std::shared_ptr<CameraData> GetCurrentCamera() { return current_camera_; }

  void ResetPhysicsWorld();
  void ResetScriptStates();

  void ResetFirstUpdate() { first_update_ = true; }

  // Register an ECS system. Systems are executed in priority order each frame.
  void AddSystem(std::unique_ptr<ISystem> system);

  template <typename T, typename... Args>
  T& AddSystem(Args&&... args) {
    auto system = std::make_unique<T>(std::forward<Args>(args)...);
    T& ref = *system;
    AddSystem(std::move(system));
    return ref;
  }

  template <typename T>
  T* GetSystem() {
    for (auto& system : systems_) {
      if (auto* cast = dynamic_cast<T*>(system.get())) {
        return cast;
      }
    }
    return nullptr;
  }

 private:
  void EnsureDefaultSkybox();

  friend class SceneManager;
  SceneHandle handle_;
  std::string name_;
  AssetHandle asset_handle_;
  std::unordered_map<urkern::UUID, entt::entity> entities_;
  entt::registry registry_;
  bool is_running_{false};
  bool is_paused_{false};
  bool first_update_{true};
  std::vector<entt::entity> scene_hierarchy_;
  // Entities to destroy, children before their parent. The set holds the
  // same entities, so queueing and unlinking do not scan the vector.
  std::vector<entt::entity> destroy_queue_;
  std::unordered_set<entt::entity> destroy_queued_;
  // This camera is used to render the scene to the current camera
  std::shared_ptr<CameraData> current_camera_;
  glm::vec2 game_view_size_{0.0f};  // zero until FitCameras
  glm::vec2 saved_view_size_{1280.0f, 720.0f};
  std::shared_ptr<Skybox> skybox_;
  std::shared_ptr<Skybox> default_skybox_;
  bool default_skybox_missing_ = false;  // so nobody looks again
  AssetHandle skybox_asset_;
  SceneFog fog_;
  AssetHandle cursor_set_asset_;
  bool keep_assets_loaded_ =
      false;  // If true, assets are never unloaded on scene switch
  bool preload_assets_ =
      false;  // If true, assets are loaded when the project opens
  UIEventSystem ui_event_system_;
  std::vector<AssetHandle> requested_assets_;
  std::vector<std::unique_ptr<ISystem>> systems_;
  std::unique_ptr<PhysicsWorld> physics_world_;
  glm::vec2 render_resolution_{0.0f, 0.0f};
  glm::vec2 viewport_origin_{0.0f, 0.0f};
  glm::vec2 viewport_display_size_{0.0f, 0.0f};
};

// Lightweight wrapper over multiple Scene pointers.
// Provides cross-scene entity iteration via ForEach.
class MultiScene {
 public:
  MultiScene() = delete;

  explicit MultiScene(std::vector<std::unique_ptr<Scene>>& scenes)
      : scenes_(scenes) {}

  MultiScene(MultiScene&) = delete;

  // Iterate entities with given components across all scenes.
  // Callback may be either (Scene&, entt::entity) or
  // (Scene&, uint8_t scene_idx, entt::entity). Also sets the renderer's
  // scene index per-scene so the pick buffer encodes the right origin.
  template <typename... Components, typename Func>
  void ForEach(Func func) {
    for (size_t i = 0; i < scenes_.size(); ++i) {
      SetSceneIndex(static_cast<uint8_t>(i));
      Scene& scene = *scenes_[i];
      for (entt::entity entity : scene.GetAllEntitiesWith<Components...>()) {
        if constexpr (std::is_invocable_v<Func&, Scene&, uint8_t,
                                          entt::entity>) {
          func(scene, static_cast<uint8_t>(i), entity);
        } else {
          static_assert(std::is_invocable_v<Func&, Scene&, entt::entity>,
                        "Callback must be (Scene&, uint8_t, entt::entity) "
                        "or (Scene&, entt::entity)");
          func(scene, entity);
        }
      }
    }
  }

  // Calls func(Scene&) for each scene, with the renderer's scene index set
  // as in ForEach.
  template <typename Func>
  void ForEachScene(Func func) {
    for (size_t i = 0; i < scenes_.size(); ++i) {
      SetSceneIndex(static_cast<uint8_t>(i));
      func(*scenes_[i]);
    }
  }

  // Primary scene (first in list - used for skybox, pipeline, etc.)
  Scene& primary() { return *scenes_.front(); }

  bool empty() const { return scenes_.empty(); }

  size_t size() const { return scenes_.size(); }

 private:
  // Defined in .cc to avoid including w_engine.h
  static void SetSceneIndex(uint8_t index);

  std::vector<std::unique_ptr<Scene>>& scenes_;
};

}  // namespace wiesel