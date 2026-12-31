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
// Created by Metehan Gezer on 05.03.2026.
//

#pragma once

#include "rendering/w_screen_compositor.h"
#include "rendering/w_ui_document_renderer.h"
#include "scene/w_entity.h"
#include "scene/w_lights.h"
#include "scene/w_scene.h"
#include "scene/w_scene_handle.h"
#include "w_pch.h"

namespace wiesel {

enum class LoadSceneMode { Single, Additive };

inline uint8_t ToInt(LoadSceneMode mode) {
  switch (mode) {
    case LoadSceneMode::Single:
      return 0;
    case LoadSceneMode::Additive:
      return 1;
  }
  return 0;
}

inline LoadSceneMode FromInt(int index) {
  switch (index) {
    case 0: return LoadSceneMode::Single;
    case 1: return LoadSceneMode::Additive;
  }
  return LoadSceneMode::Single;
}

inline std::string ToString(const LoadSceneMode& mode) {
  switch (mode) {
    case LoadSceneMode::Single:
      return "Single";
    case LoadSceneMode::Additive:
      return "Additive";
  }
  return "Invalid";
}

class SceneManager {
 public:
  SceneManager() = default;
  ~SceneManager();

  // Resolve a SceneHandle to a Scene pointer.
  // Returns nullptr if the scene was destroyed.
  Scene* Get(SceneHandle handle) const;

  // Scene ownership - SceneManager is the sole owner
  Scene* CreateScene();

  WIESEL_GETTER_FN SceneHandle GetActiveSceneHandle() const {
    return active_scene_ ? active_scene_->GetHandle() : SceneHandle{};
  }

  Scene* GetActiveScene() const { return active_scene_; }

  void SetActiveScene(Scene* scene) { active_scene_ = scene; }

  WIESEL_GETTER_FN const std::vector<std::unique_ptr<Scene>>& GetLoadedScenes() const {
    return loaded_scenes_;
  }

  MultiScene& GetMultiScene() { return multi_scene_; }

  // The first loaded scene that came from the given scene asset.
  WIESEL_GETTER_FN Scene* FindScene(const AssetHandle& scene_asset) const;

  // Synchronous scene loading - loads immediately and returns the scene.
  // Single: replaces all loaded scenes with the new one.
  // Additive: loads on top of existing scenes.
  Scene* LoadScene(const AssetHandle& scene_asset,
                   LoadSceneMode mode = LoadSceneMode::Single);

  // Async scene loading - queued for next BeginFrame.
  // Safe to call from scripts during update.
  void LoadSceneAsync(const AssetHandle& scene_asset,
                      LoadSceneMode mode = LoadSceneMode::Single);

  // Unloads an additively loaded scene. Queued: the scene stays loaded for
  // the rest of the frame and leaves before the next one begins, so this is
  // safe to call from scripts during update.
  void UnloadScene(Scene* scene);
  // At once, at the end of the program.
  void UnloadAll();

  // Immediately unload all additively-loaded scenes (keeps only the active scene)
  void UnloadAllAdditiveScenes();

  // Move an entity (and optionally its children) from one scene to another.
  // Returns the new Entity in the target scene (old entity handle is invalidated).
  Entity MoveEntityToScene(Entity entity, Scene* target_scene,
                           bool move_children = true);

  // Load with an intermediate loading screen scene
  void LoadSceneWithLoading(const AssetHandle& target_scene,
                            const AssetHandle& loading_scene);

  // Query async loading state (for loading screen scripts)
  float GetLoadProgress() const { return load_progress_; }

  bool IsSceneReady() const { return scene_ready_; }

  // Switch to the async-loaded scene (call from loading screen when ready)
  void ActivateLoadedScene();

  // Check if any async scene loads are pending
  bool HasPendingSceneLoad() const { return !pending_async_loads_.empty(); }

  // Rendering

  // Draws what every enabled camera sees and the canvases of the screen into
  // one picture, see game_picture(). False when no camera is enabled.
  bool RenderGameView();

  // The picture of the last RenderGameView, null before the first one.
  std::shared_ptr<AttachmentTexture> game_picture() const {
    return compositor_ ? compositor_->picture() : nullptr;
  }

  // To draw it with, of the layout "Present".
  std::shared_ptr<DescriptorSet> game_picture_descriptor() const {
    return compositor_ ? compositor_->descriptor() : nullptr;
  }

  bool RenderEditorView(CameraComponent& camera, TransformComponent& transform,
                        bool show_grid = false);

  struct ExternalViewOptions {
    bool show_grid = false;
    // Editor icons for cameras, lights and emitters.
    bool show_icons = true;
  };

  // Renders any set of scenes through a camera that lives outside them, with
  // the default pipeline. `camera_scene` lends its per-view camera buffer and
  // `graph` is the caller's to keep between frames. RenderEditorView is this
  // over the loaded scenes; an editor tool with its own preview scene calls it
  // directly.
  bool RenderExternalView(MultiScene& scenes, Scene& camera_scene,
                          CameraComponent& camera,
                          TransformComponent& transform,
                          const ExternalViewOptions& options,
                          std::shared_ptr<RenderGraph>& graph);

  // Per-frame lifecycle
  bool BeginFrame();
  void EndFrame();

  void ClearPending() {
    pending_async_loads_.clear();
    unload_requests_.clear();
    pending_unloads_.clear();
    target_scene_asset_ = {};
    target_scene_.reset();
    scene_ready_ = false;
    load_progress_ = 0.0f;
    auto_activate_ = false;
  }

  void UnloadUnusedAssets(const std::vector<AssetHandle>& old_assets,
                          const std::vector<AssetHandle>& new_assets);

  // These reach every loaded scene through WalkLoadedScenes, so a script may
  // load and unload scenes from inside them.
  void OnUpdate(float_t delta_time);
  // See Scene::FitCameras.
  void FitCameras(const glm::vec2& size);
  void OnUpdateEditor(float_t delta_time);
  // Goes to the scenes loaded when the event arrived. A scene a handler
  // loads does not get the event that loaded it.
  void OnEvent(Event& event);

  std::shared_ptr<RenderPipeline> GetDefaultPipeline() {
    return default_pipeline_;
  }

  uint32_t GetPipelineVersion() const { return pipeline_version_; }

  std::shared_ptr<RenderGraph> GetExternalRenderGraph() const {
    return external_render_graph_;
  }

 private:
  void ProcessPendingAsyncLoads();
  void ProcessUnloadRequests();
  void ProcessPendingUnloads();

  // The loaded scene that comes next in load order after the one with
  // handle id `after`, among those with an id below `end`. Null at the end.
  Scene* NextLoadedScene(uint32_t after, uint32_t end) const;

  // Calls `visit` for each loaded scene in load order. Nothing is held
  // across a call, which may load and unload scenes: a scene that is gone by
  // its turn is skipped, and one loaded on the way is visited too unless
  // `include_new` is false.
  template <typename Visit>
  void WalkLoadedScenes(Visit&& visit, bool include_new = true) {
    uint32_t end = include_new ? UINT32_MAX : next_scene_id_;
    uint32_t last = 0;
    while (Scene* scene = NextLoadedScene(last, end)) {
      last = scene->GetHandle().id;
      visit(*scene);
    }
  }

  // Gathers the lights of every loaded scene for the frame, which all of its
  // cameras share. Over the light limit, the point lights nearest to one of
  // the `views` are the ones kept.
  void AccumulateLights(std::span<const glm::vec3> views);
  void EnsureDefaultResources();
  // Builds the targets of a camera again when the pipeline or a size has
  // changed, and tells whether it did.
  bool SetupCameraResources(RenderPipeline& pipeline, RenderContext& ctx) const;
  void CreateDefaultPipeline();
  // Builds the graph of a camera and runs it.
  void RunPipeline(RenderPipeline& pipeline, RenderContext& ctx,
                   std::shared_ptr<RenderGraph>& graph, Scene& camera_scene,
                   TransformComponent& transform) const;

  // Fills an empty scene from its asset. False when that does not exist or
  // is broken.
  bool ReadScene(Scene& scene, const AssetHandle& scene_asset);
  Scene* LoadAdditive(const AssetHandle& scene_asset);
  bool ReplacePrimaryScene(const AssetHandle& scene_asset);

  void UnloadUnusedAssetsForScene(const std::vector<AssetHandle>& scene_assets);

  glm::vec2 fitted_size_{0.0f};  // of the last FitCameras

  // Handle ID counter
  uint32_t next_scene_id_ = 1;
  SceneHandle AllocateHandle();

  Scene* active_scene_ = nullptr;
  std::vector<std::unique_ptr<Scene>> loaded_scenes_;
  MultiScene multi_scene_{loaded_scenes_};

  struct PendingAsyncLoad {
    AssetHandle scene_asset;
    LoadSceneMode mode;
  };

  std::vector<PendingAsyncLoad> pending_async_loads_;
  // Scenes UnloadScene asked for, taken out at the next BeginFrame.
  std::vector<SceneHandle> unload_requests_;
  // Old scenes kept alive until end of frame, then destroyed
  std::vector<std::unique_ptr<Scene>> pending_unloads_;

  // Async loading state
  AssetHandle target_scene_asset_;
  std::unique_ptr<Scene> target_scene_;
  float load_progress_ = 0.0f;
  bool scene_ready_ = false;
  bool auto_activate_ = false;

  // Rendering state
  std::shared_ptr<RenderPipeline> default_pipeline_;
  std::unique_ptr<UIDocumentRenderer> document_renderer_;
  std::unique_ptr<ScreenCompositor> compositor_;
  std::shared_ptr<RenderGraph> external_render_graph_;
  uint32_t pipeline_version_ = 0;
  LightGatherer light_gatherer_;
  LightsSkipped lights_skipped_;
};

}  // namespace wiesel
