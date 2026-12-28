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

#include "scene/w_scene_manager.h"

#include <unordered_set>

#include "asset/w_asset_manager.h"
#include "math/w_math.h"
#include "rendering/features/w_billboard_feature.h"
#include "rendering/features/w_bloom_feature.h"
#include "rendering/features/w_canvas_feature.h"
#include "rendering/features/w_composite_feature.h"
#include "rendering/features/w_debug_collider_feature.h"
#include "rendering/features/w_fxaa_feature.h"
#include "rendering/features/w_geometry_feature.h"
#include "rendering/features/w_grid_feature.h"
#include "rendering/features/w_ibl_feature.h"
#include "rendering/features/w_lighting_feature.h"
#include "rendering/features/w_motion_blur_feature.h"
#include "rendering/features/w_particle_feature.h"
#include "rendering/features/w_reflection_feature.h"
#include "rendering/features/w_rt_shadow_feature.h"
#include "rendering/features/w_selection_outline_feature.h"
#include "rendering/features/w_shadow_feature.h"
#include "rendering/features/w_sprite_feature.h"
#include "rendering/features/w_ssao_feature.h"
#include "rendering/features/w_taa_feature.h"
#include "rendering/features/w_tone_map_feature.h"
#include "rendering/features/w_toon_feature.h"
#include "rendering/features/w_transparency_feature.h"
#include "rendering/w_renderer.h"
#include "scene/w_component_registry.h"
#include "scene/w_lights.h"
#include "scene/w_scene_serializer.h"
#include "systems/w_canvas_system.h"
#include "util/w_logger.h"
#include "w_engine.h"

namespace wiesel {

SceneHandle SceneManager::AllocateHandle() {
  return SceneHandle{next_scene_id_++};
}

Scene* SceneManager::Get(SceneHandle handle) const {
  if (!handle) {
    return nullptr;
  }
  for (auto& scene : loaded_scenes_) {
    if (scene->GetHandle() == handle) {
      return scene.get();
    }
  }
  return nullptr;
}

Scene* SceneManager::CreateScene() {
  loaded_scenes_.clear();
  auto& scene = loaded_scenes_.emplace_back(std::make_unique<Scene>());
  scene->handle_ = AllocateHandle();
  active_scene_ = scene.get();
  return active_scene_;
}

Scene* SceneManager::FindScene(const std::string& name) const {
  for (auto& scene : loaded_scenes_) {
    if (scene->GetName() == name) {
      return scene.get();
    }
  }
  return nullptr;
}

void SceneManager::RegisterScene(const std::string& name,
                                 const std::string& vfs_path) {
  registered_scenes_[name] = vfs_path;
  LOG_INFO("Registered scene '{}' at {}", name, vfs_path);
}

void SceneManager::UnregisterScene(const std::string& name) {
  registered_scenes_.erase(name);
}

std::string SceneManager::DeriveNameFromPath(const std::string& vfs_path) {
  std::string name = vfs_path;
  auto slash = name.find_last_of('/');
  if (slash != std::string::npos) {
    name = name.substr(slash + 1);
  }
  auto dot = name.find_last_of('.');
  if (dot != std::string::npos) {
    name = name.substr(0, dot);
  }
  return name;
}

// Synchronous loading
Scene* SceneManager::LoadScene(const std::string& name, LoadSceneMode mode) {
  auto it = registered_scenes_.find(name);
  if (it == registered_scenes_.end()) {
    LOG_ERROR("Scene '{}' not registered", name);
    return nullptr;
  }
  return LoadSceneFromPath(it->second, mode);
}

Scene* SceneManager::LoadSceneFromPath(const std::string& vfs_path,
                                       LoadSceneMode mode) {
  if (mode == LoadSceneMode::Single) {
    if (ReplacePrimaryScene(vfs_path)) {
      return active_scene_;
    }
    return nullptr;
  }
  return LoadAdditiveFromPath(vfs_path, DeriveNameFromPath(vfs_path));
}

// Async loading (queued for next BeginFrame)
void SceneManager::LoadSceneAsync(const std::string& name, LoadSceneMode mode) {
  auto it = registered_scenes_.find(name);
  if (it == registered_scenes_.end()) {
    LOG_ERROR("Scene '{}' not registered", name);
    return;
  }
  pending_async_loads_.push_back({it->second, name, mode});
  LOG_INFO("Queued async scene load: '{}' ({})", name,
           mode == LoadSceneMode::Single ? "single" : "additive");
}

void SceneManager::LoadSceneAsyncFromPath(const std::string& vfs_path,
                                          LoadSceneMode mode) {
  pending_async_loads_.push_back(
      {vfs_path, DeriveNameFromPath(vfs_path), mode});
  LOG_INFO("Queued async scene load from path: {} ({})", vfs_path,
           mode == LoadSceneMode::Single ? "single" : "additive");
}

void SceneManager::UnloadScene(Scene* scene) {
  if (!scene) {
    return;
  }
  if (scene == active_scene_) {
    LOG_WARN(
        "Cannot unload the active scene via UnloadScene, use LoadScene to "
        "replace it");
    return;
  }
  auto loaded = std::ranges::find_if(
      loaded_scenes_, [scene](const std::unique_ptr<Scene>& candidate) {
        return candidate.get() == scene;
      });
  if (loaded == loaded_scenes_.end()) {
    LOG_WARN("UnloadScene: scene not found in loaded scenes");
    return;
  }
  SceneHandle handle = scene->GetHandle();
  if (std::ranges::find(unload_requests_, handle) != unload_requests_.end()) {
    return;
  }
  unload_requests_.push_back(handle);
  LOG_INFO("Queued scene unload: '{}'", scene->GetName());
}

void SceneManager::UnloadScene(const std::string& name) {
  Scene* scene = FindScene(name);
  if (!scene) {
    LOG_ERROR("Scene '{}' not found in loaded scenes", name);
    return;
  }
  UnloadScene(scene);
}

bool SceneManager::ReplacePrimaryScene(const std::string& vfs_path) {
  // Save old asset list for cleanup
  std::vector<AssetHandle> old_assets;
  bool old_keep_loaded = false;
  if (active_scene_) {
    old_assets = active_scene_->GetRequestedAssets();
    old_keep_loaded = active_scene_->GetKeepAssetsLoaded();
  }

  // Move all existing scenes to pending_unloads_
  for (auto& scene : loaded_scenes_) {
    pending_unloads_.push_back(std::move(scene));
  }
  loaded_scenes_.clear();

  // Create a fresh scene
  auto& new_scene = loaded_scenes_.emplace_back(std::make_unique<Scene>());
  new_scene->handle_ = AllocateHandle();
  new_scene->SetSourcePath(vfs_path);
  new_scene->SetName(DeriveNameFromPath(vfs_path));
  active_scene_ = new_scene.get();

  // Through the cache, so restarting a level does not reparse it.
  if (!scene_serializer::DeserializeFromFile(*active_scene_, vfs_path)) {
    LOG_ERROR("Failed to load scene: {}", vfs_path);
    return false;
  }

  // Unload assets the old scene used but the new scene doesn't,
  // unless the old scene had keep_assets_loaded set
  if (!old_keep_loaded) {
    UnloadUnusedAssets(old_assets, active_scene_->GetRequestedAssets());
  }

  // Setup cameras
  for (entt::entity entity :
       active_scene_->GetAllEntitiesWith<CameraComponent>()) {
    auto& cam = active_scene_->GetComponent<CameraComponent>(entity);
    if (auto renderer = Engine::renderer()) {
      renderer->SetupCameraComponent(cam);
    }
  }

  active_scene_->ResetFirstUpdate();
  LOG_INFO("Scene loaded: {}", vfs_path);
  return true;
}

Scene* SceneManager::LoadAdditiveFromPath(const std::string& vfs_path,
                                          const std::string& name) {
  std::unique_ptr<Scene> new_scene = std::make_unique<Scene>();
  new_scene->handle_ = AllocateHandle();
  new_scene->SetSourcePath(vfs_path);
  new_scene->SetName(name);
  // Additive loading is the case that most obviously repeats: the same room
  // placed several times used to be parsed once per placement.
  if (!scene_serializer::DeserializeFromFile(*new_scene, vfs_path)) {
    LOG_ERROR("Failed to load additive scene: {}", vfs_path);
    return nullptr;
  }

  // Setup cameras
  for (entt::entity entity :
       new_scene->GetAllEntitiesWith<CameraComponent>()) {
    auto& cam = new_scene->GetComponent<CameraComponent>(entity);
    if (auto renderer = Engine::renderer()) {
      renderer->SetupCameraComponent(cam);
    }
  }

  new_scene->ResetFirstUpdate();
  Scene* result = new_scene.get();
  loaded_scenes_.push_back(std::move(new_scene));
  LOG_INFO("Additive scene loaded: '{}' ({})", name, vfs_path);
  return result;
}

bool SceneManager::BeginFrame() {
  if (!active_scene_) {
    return false;
  }

  // Poll async asset loading progress via target scene's own tracking
  if (target_scene_ && !scene_ready_) {
    load_progress_ = target_scene_->GetAssetLoadProgress();
    if (target_scene_->AreAssetsReady()) {
      scene_ready_ = true;
      target_scene_.reset();
      LOG_INFO("Target scene assets pre-loaded");
    }
  }

  // Auto-activate target scene when pre-loading is done
  if (auto_activate_ && scene_ready_ && !target_scene_path_.empty()) {
    ActivateLoadedScene();
  }

  ProcessUnloadRequests();
  ProcessPendingAsyncLoads();
  return false;
}

void SceneManager::LoadSceneWithLoading(const std::string& target_scene,
                                        const std::string& loading_scene) {
  std::map<std::string, std::string>::iterator target_it =
      registered_scenes_.find(target_scene);
  std::map<std::string, std::string>::iterator loading_it =
      registered_scenes_.find(loading_scene);
  if (target_it == registered_scenes_.end()) {
    LOG_ERROR("Target scene '{}' not registered", target_scene);
    return;
  }
  if (loading_it == registered_scenes_.end()) {
    LOG_ERROR("Loading scene '{}' not registered", loading_scene);
    return;
  }

  target_scene_path_ = target_it->second;
  load_progress_ = 0.0f;
  scene_ready_ = false;
  auto_activate_ = true;

  // Switch to loading scene immediately (async single)
  pending_async_loads_.push_back(
      {loading_it->second, loading_scene, LoadSceneMode::Single});
  LOG_INFO("Loading via intermediate scene: {} -> {}", loading_it->second,
           target_it->second);

  target_scene_ = std::make_unique<Scene>();
  target_scene_->handle_ = AllocateHandle();
  if (!scene_serializer::DeserializeFromFile(*target_scene_,
                                            target_scene_path_)) {
    LOG_ERROR("Failed to pre-parse target scene: {}", target_scene_path_);
    target_scene_.reset();
    load_progress_ = 1.0f;
    scene_ready_ = true;
    return;
  }

  if (target_scene_->AreAssetsReady()) {
    // All assets already loaded (or no async assets)
    target_scene_.reset();
    load_progress_ = 1.0f;
    scene_ready_ = true;
    return;
  }

  LOG_INFO("Pre-loading assets for target scene (progress: {:.0f}%)",
           target_scene_->GetAssetLoadProgress() * 100.0f);
}

void SceneManager::ActivateLoadedScene() {
  if (!scene_ready_ || target_scene_path_.empty()) {
    LOG_WARN("No scene ready to activate");
    return;
  }

  pending_async_loads_.push_back({target_scene_path_,
                                  DeriveNameFromPath(target_scene_path_),
                                  LoadSceneMode::Single});
  target_scene_path_.clear();
  load_progress_ = 0.0f;
  scene_ready_ = false;
  auto_activate_ = false;
  LOG_INFO("Activating loaded scene");
}

void SceneManager::FitCameras(const glm::vec2& size) {
  WalkLoadedScenes([&size](Scene& scene) { scene.FitCameras(size); });
}

void SceneManager::EndFrame() {
  // Destroy callbacks are script code too.
  WalkLoadedScenes([](Scene& scene) { scene.ProcessDestroyQueue(); });
  ProcessPendingUnloads();
}

void SceneManager::UnloadAll() {
  WalkLoadedScenes([](Scene& scene) { scene.EndBehaviors(); });
  loaded_scenes_.clear();
  pending_unloads_.clear();
  target_scene_ = nullptr;
  active_scene_ = nullptr;
}

SceneManager::~SceneManager() {
  UnloadAll();
  default_pipeline_ = nullptr;
  external_render_graph_ = nullptr;
}

void SceneManager::AccumulateLights(const glm::vec3* focus) {
  bool particle_lights = Engine::renderer()->options().particle_lights_enabled;
  for (auto& scene : loaded_scenes_) {
    light_gatherer_.Add(*scene);
    if (particle_lights) {
      light_gatherer_.AddParticlesOf(*scene);
    }
  }
  LightsSkipped skipped =
      light_gatherer_.Write(Engine::renderer()->lights_uniform_data_,
                            Engine::renderer()->point_lights_, focus);
  if (skipped != lights_skipped_) {
    lights_skipped_ = skipped;
    if (skipped.direct > 0 || skipped.point > 0) {
      LOG_WARN(
          "Over the limit of {} directional and {} point lights: {} and {} "
          "are not drawn. Point lights nearest the camera are kept.",
          MAX_LIGHTS, kMaxPointLights, skipped.direct, skipped.point);
    }
  }
}

const glm::vec3* SceneManager::FindFirstCameraPosition(glm::vec3& position) {
  for (auto& scene : loaded_scenes_) {
    for (auto [entity, camera, transform] :
         scene->GetRegistry()
             .view<CameraComponent, TransformComponent>()
             .each()) {
      if (camera.enabled) {
        position = transform.GetWorldPosition();
        return &position;
      }
    }
  }
  return nullptr;
}

void SceneManager::EnsureDefaultResources() {
  if (!active_scene_) {
    return;
  }
  active_scene_->EnsureDefaultSkybox();
  auto renderer = Engine::renderer();
  if (!default_pipeline_) {
    CreateDefaultPipeline();
  }
  if (renderer->NeedsRecreateResources()) {
    renderer->ClearRecreateResources();
    CreateDefaultPipeline();
  }
}

void SceneManager::CreateDefaultPipeline() {
  auto renderer = Engine::renderer();
  ++pipeline_version_;
  external_render_graph_ = nullptr;
  default_pipeline_ = std::make_shared<RenderPipeline>(renderer);
  default_pipeline_->AddFeature<ShadowFeature>(renderer);
  default_pipeline_->AddFeature<GeometryFeature>(renderer);
  if (renderer->IsRayTracingSupported()) {
    default_pipeline_->AddFeature<RTShadowFeature>(renderer);
  }
  default_pipeline_->AddFeature<SSAOFeature>(renderer);
  default_pipeline_->AddFeature<IBLFeature>(renderer);
  default_pipeline_->AddFeature<LightingFeature>(renderer);
  default_pipeline_->AddFeature<ReflectionFeature>(renderer);
  default_pipeline_->AddFeature<TransparencyFeature>(renderer);
  default_pipeline_->AddFeature<ParticleFeature>(renderer);
  default_pipeline_->AddFeature<GridFeature>(renderer);
  default_pipeline_->AddFeature<SpriteFeature>(renderer);
  default_pipeline_->AddFeature<CompositeFeature>(renderer);
  // Before the overlays and anti-aliasing: outlines get smoothed, and the
  // selection outline and UI are not posterized.
  default_pipeline_->AddFeature<ToonFeature>(renderer);
  default_pipeline_->AddFeature<SelectionOutlineFeature>(renderer);
  default_pipeline_->AddFeature<TAAFeature>(renderer);
  default_pipeline_->AddFeature<BloomFeature>(renderer);
  default_pipeline_->AddFeature<MotionBlurFeature>(renderer);
  default_pipeline_->AddFeature<ToneMapFeature>(renderer);
  default_pipeline_->AddFeature<FXAAFeature>(renderer);
  default_pipeline_->AddFeature<BillboardFeature>(renderer);
  default_pipeline_->AddFeature<CanvasFeature>(renderer);
  default_pipeline_->AddFeature<DebugColliderFeature>(renderer);
}

bool SceneManager::RenderGameView() {
  if (loaded_scenes_.empty()) {
    return false;
  }

  PROFILE_ZONE_SCOPED_N("SceneManager::RenderGameView");
  auto renderer = Engine::renderer();
  EnsureDefaultResources();
  // One light list serves every camera, so the first one decides which
  // point lights stay when there are too many.
  glm::vec3 light_focus;
  AccumulateLights(FindFirstCameraPosition(light_focus));
  auto& default_pipeline = *default_pipeline_;
  bool has_camera = false;

  // Find the first enabled camera's viewport size for canvas layout
  glm::vec2 canvas_viewport = {0, 0};
  for (auto& scene : loaded_scenes_) {
    for (entt::entity e : scene->GetAllEntitiesWith<CameraComponent>()) {
      auto& cam = scene->GetComponent<CameraComponent>(e);
      if (cam.enabled) {
        canvas_viewport = cam.viewport_size;
        break;
      }
    }
    if (canvas_viewport.x > 0) {
      break;
    }
  }

  // Compute canvas layout for ALL scenes using the camera viewport
  if (canvas_viewport.x > 0) {
    for (auto& scene : loaded_scenes_) {
      CanvasSystem canvas_system;
      canvas_system.Update(*scene, canvas_viewport);
    }
  }

  // Render each camera across all loaded scenes
  for (auto& scene : loaded_scenes_) {
    for (entt::entity camera_entity :
         scene->GetAllEntitiesWith<CameraComponent, TransformComponent>()) {
      auto& camera = scene->GetComponent<CameraComponent>(camera_entity);
      auto& camera_transform =
          scene->GetComponent<TransformComponent>(camera_entity);
      if (!camera.enabled) {
        continue;
      }

      // Apply scene render resolution if set
      glm::vec2 res = scene->GetRenderResolution();
      if (res.x > 0 && res.y > 0) {
        if (res.x != camera.viewport_size.x ||
            res.y != camera.viewport_size.y) {
          camera.viewport_size = res;
          camera.aspect_ratio = res.x / res.y;
          camera.view_changed = true;
        }
      }

      // Rebuild resources if pipeline version or viewport changed
      if (camera.resource_pipeline_version != pipeline_version_ ||
          camera.resource_viewport_size != camera.viewport_size) {
        RenderContext ctx{*renderer,
                          multi_scene_,
                          camera,
                          camera.resource_pool,
                          camera.viewport_size,
                          false,
                          false,
                          camera_entity};
        auto& pipeline =
            camera.render_pipeline ? *camera.render_pipeline : default_pipeline;
        pipeline.SetupResources(ctx);
        camera.resource_pipeline_version = pipeline_version_;
        camera.resource_viewport_size = camera.viewport_size;
        camera.render_graph = nullptr;
      }

      scene->GetCurrentCamera()->TransferFrom(camera, camera_transform);
      renderer->SetCameraData(scene->GetCurrentCamera());
      renderer->UpdateUniformData();

      // Build render graph with all scenes visible to this camera
      if (!camera.render_graph) {
        camera.render_graph = std::make_shared<RenderGraph>(*renderer);
      } else {
        camera.render_graph->Clear();
      }
      {
        RenderContext graph_ctx{*renderer,
                                multi_scene_,
                                camera,
                                camera.resource_pool,
                                camera.viewport_size,
                                false,
                                false,
                                camera_entity};
        auto& pipeline =
            camera.render_pipeline ? *camera.render_pipeline : default_pipeline;
        pipeline.BuildRenderGraph(*camera.render_graph, graph_ctx);
        camera.render_graph->Compile();
      }
      camera.render_graph->Execute(renderer->GetCommandBuffer().handle_);
      // The camera's final pipeline output is about to be sampled by the
      // compositor (ImGui editor viewport or the renderer's present blit).
      // Both paths expect SHADER_READ_ONLY_OPTIMAL, not the attachment layout
      // the last pass left it in.
      if (auto out = camera.resource_pool.GetTexture("PipelineOutput");
          out && !out->images_.empty() &&
          out->current_layout_ != VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL) {
        renderer->TransitionImageLayout(
            renderer->GetCommandBuffer().handle_, out->images_[0], out->format_,
            out->current_layout_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 1, 0,
            1);
        out->current_layout_ = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
      }
      camera.prev_view_projection = camera.projection * camera.view_matrix;
      has_camera = true;
    }
  }
  return has_camera;
}

bool SceneManager::RenderEditorView(CameraComponent& camera,
                                    TransformComponent& transform,
                                    bool show_grid) {
  if (loaded_scenes_.empty()) {
    return false;
  }
  ExternalViewOptions options;
  options.show_grid = show_grid;
  return RenderExternalView(multi_scene_, *active_scene_, camera, transform,
                            options, external_render_graph_);
}

bool SceneManager::RenderExternalView(MultiScene& scenes, Scene& camera_scene,
                                      CameraComponent& camera,
                                      TransformComponent& transform,
                                      const ExternalViewOptions& options,
                                      std::shared_ptr<RenderGraph>& graph) {
  if (scenes.empty()) {
    return false;
  }
  if (camera.viewport_size.x <= 0 || camera.viewport_size.y <= 0) {
    return false;
  }

  PROFILE_ZONE_SCOPED_N("SceneManager::RenderExternalView");
  auto renderer = Engine::renderer();
  EnsureDefaultResources();
  if (!default_pipeline_) {
    return false;
  }
  AccumulateLights(&transform.GetPosition());
  auto& default_pipeline = *default_pipeline_;

  // Compute canvas layout for all scenes
  scenes.ForEachScene([&camera](Scene& scene) {
    CanvasSystem canvas_system;
    canvas_system.Update(scene, camera.viewport_size);
  });

  // Compute transform matrix (no entity hierarchy for external camera)
  glm::mat4 R = math::EulerToMatrix(transform.GetRotation());
  glm::mat4 T = glm::translate(glm::mat4(1.0f), transform.GetPosition());
  glm::mat4 S = glm::scale(glm::mat4(1.0f), transform.GetScale());
  transform.SetTransformMatrix(T * R * S);

  if (camera.view_changed) {
    camera.UpdateProjection();
    camera.view_changed = false;
  }
  camera.UpdateView(transform.GetTransformMatrix());
  camera.UpdateAll();

  auto& lights = renderer->lights_uniform_data_;
  if (HasSun(lights) && renderer->options().shadows_enabled) {
    camera.ComputeCascades(-glm::normalize(lights.direct_lights[0].direction));
  } else {
    camera.does_shadow_pass = false;
  }

  // Rebuild resources if pipeline version or viewport changed
  if (camera.resource_pipeline_version != pipeline_version_ ||
      camera.resource_viewport_size != camera.viewport_size) {
    RenderContext ctx{*renderer,
                      scenes,
                      camera,
                      camera.resource_pool,
                      camera.viewport_size,
                      true,
                      options.show_grid};
    ctx.show_icons = options.show_icons;
    auto& pipeline =
        camera.render_pipeline ? *camera.render_pipeline : default_pipeline;
    pipeline.SetupResources(ctx);
    camera.resource_pipeline_version = pipeline_version_;
    camera.resource_viewport_size = camera.viewport_size;
    graph = nullptr;
  }

  camera_scene.GetCurrentCamera()->TransferFrom(camera, transform);
  renderer->SetCameraData(camera_scene.GetCurrentCamera());
  renderer->UpdateUniformData();

  if (!graph) {
    graph = std::make_shared<RenderGraph>(*renderer);
  } else {
    graph->Clear();
  }
  RenderContext ctx{*renderer,
                    scenes,
                    camera,
                    camera.resource_pool,
                    camera.viewport_size,
                    true,
                    options.show_grid};
  ctx.show_icons = options.show_icons;
  auto& pipeline =
      camera.render_pipeline ? *camera.render_pipeline : default_pipeline;
  pipeline.BuildRenderGraph(*graph, ctx);
  graph->Compile();
  graph->Execute(renderer->GetCommandBuffer().handle_);

  if (auto out = camera.resource_pool.GetTexture("PipelineOutput");
      out && !out->images_.empty() &&
      out->current_layout_ != VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL) {
    renderer->TransitionImageLayout(
        renderer->GetCommandBuffer().handle_, out->images_[0], out->format_,
        out->current_layout_, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 1, 0, 1);
    out->current_layout_ = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
  }

  camera.prev_view_projection = camera.projection * camera.view_matrix;
  return true;
}

Scene* SceneManager::NextLoadedScene(uint32_t after, uint32_t end) const {
  Scene* next = nullptr;
  for (const std::unique_ptr<Scene>& scene : loaded_scenes_) {
    uint32_t id = scene->GetHandle().id;
    if (id > after && id < end && (!next || id < next->GetHandle().id)) {
      next = scene.get();
    }
  }
  return next;
}

void SceneManager::OnUpdate(float_t delta_time) {
  WalkLoadedScenes([delta_time](Scene& scene) { scene.OnUpdate(delta_time); });
}

void SceneManager::OnUpdateEditor(float_t delta_time) {
  WalkLoadedScenes(
      [delta_time](Scene& scene) { scene.OnUpdateEditor(delta_time); });
}

void SceneManager::OnEvent(Event& event) {
  // TOCHECK: unrun, a headless run has no input events.
  WalkLoadedScenes([&event](Scene& scene) { scene.OnEvent(event); }, false);
}

void SceneManager::UnloadUnusedAssets(
    const std::vector<AssetHandle>& old_assets,
    const std::vector<AssetHandle>& new_assets) {
  int unloaded = 0;
  for (const auto& old_handle : old_assets) {
    // Check if new scene still needs this asset
    bool still_needed = false;
    for (const auto& new_handle : new_assets) {
      if (old_handle == new_handle) {
        still_needed = true;
        break;
      }
    }
    if (still_needed) {
      continue;
    }

    // Only unload if actually loaded
    auto state = Engine::asset_manager().GetLoadState(old_handle);
    if (state == AssetLoadState::Loaded) {
      Engine::asset_manager().Unload(old_handle);
      unloaded++;
    }
  }
  if (unloaded > 0) {
    LOG_INFO("Unloaded {} unused assets from previous scene", unloaded);
  }
}

void SceneManager::UnloadUnusedAssetsForScene(
    const std::vector<AssetHandle>& scene_assets) {
  // Collect all assets still needed by remaining loaded scenes
  std::unordered_set<urkern::UUID> still_needed;
  for (auto& loaded : loaded_scenes_) {
    for (auto& handle : loaded->GetRequestedAssets()) {
      still_needed.insert(handle.id);
    }
  }

  int unloaded = 0;
  for (const auto& handle : scene_assets) {
    if (still_needed.contains(handle.id)) {
      continue;
    }
    auto state = Engine::asset_manager().GetLoadState(handle);
    if (state == AssetLoadState::Loaded) {
      Engine::asset_manager().Unload(handle);
      unloaded++;
    }
  }
  if (unloaded > 0) {
    LOG_INFO("Unloaded {} unused assets from removed scene", unloaded);
  }
}

void SceneManager::UnloadAllAdditiveScenes() {
  if (loaded_scenes_.size() <= 1) {
    return;
  }

  // Move all non-active scenes to pending_unloads_
  std::unique_ptr<Scene> active_owned;
  for (auto& scene : loaded_scenes_) {
    if (scene.get() == active_scene_) {
      active_owned = std::move(scene);
    } else {
      pending_unloads_.push_back(std::move(scene));
    }
  }
  loaded_scenes_.clear();
  loaded_scenes_.push_back(std::move(active_owned));

  LOG_INFO("Unloaded all additive scenes");
}

void SceneManager::ProcessPendingAsyncLoads() {
  if (pending_async_loads_.empty()) {
    return;
  }

  std::vector<PendingAsyncLoad> loads;
  loads.swap(pending_async_loads_);

  for (const auto& load : loads) {
    if (load.mode == LoadSceneMode::Single) {
      ReplacePrimaryScene(load.vfs_path);
    } else {
      LoadAdditiveFromPath(load.vfs_path, load.name);
    }
  }
}

void SceneManager::ProcessUnloadRequests() {
  std::vector<SceneHandle> requests;
  requests.swap(unload_requests_);
  for (SceneHandle handle : requests) {
    auto loaded = std::ranges::find_if(
        loaded_scenes_, [handle](const std::unique_ptr<Scene>& candidate) {
          return candidate->GetHandle() == handle;
        });
    // Gone already when a load replaced the scenes since the request.
    if (loaded == loaded_scenes_.end() || loaded->get() == active_scene_) {
      continue;
    }
    pending_unloads_.push_back(std::move(*loaded));
    loaded_scenes_.erase(loaded);
  }
}

void SceneManager::ProcessPendingUnloads() {
  // Destroying a scene runs its scripts' destroy callbacks, which can retire
  // more scenes, so the list is taken first.
  std::vector<std::unique_ptr<Scene>> unloads;
  unloads.swap(pending_unloads_);
}

Entity SceneManager::MoveEntityToScene(Entity entity, Scene* target_scene,
                                       bool move_children) {
  Scene* source_scene = entity.GetScene();
  if (!source_scene) {
    LOG_ERROR("MoveEntityToScene: entity has no source scene");
    return {entt::null, nullptr};
  }
  if (source_scene == target_scene) {
    LOG_WARN("MoveEntityToScene: entity is already in the target scene");
    return entity;
  }

  // Collect entity subtree in depth-first order
  struct EntityData {
    urkern::UUID uuid;
    std::string name;
    std::vector<std::string> tags;
    urkern::UUID parent_uuid;
    nlohmann::json components;
  };

  std::vector<EntityData> entity_list;
  std::function<void(entt::entity, urkern::UUID)> collect;
  collect = [&](entt::entity handle, urkern::UUID parent_uuid) {
    EntityData data;
    data.uuid = source_scene->GetComponent<IdComponent>(handle).Id;
    auto& tag_comp = source_scene->GetComponent<TagComponent>(handle);
    data.name = tag_comp.name;
    data.tags = tag_comp.tags;
    data.parent_uuid = parent_uuid;

    Entity ent{handle, source_scene};
    ComponentRegistry::SerializeAll(ent, data.components);

    entity_list.push_back(std::move(data));

    if (move_children && source_scene->HasComponent<TreeComponent>(handle)) {
      auto& tree = source_scene->GetComponent<TreeComponent>(handle);
      for (auto child : tree.children) {
        collect(child, entity_list.back().uuid);
      }
    }
  };

  urkern::UUID root_uuid = entity.GetUUID();
  collect(entity.handle(), urkern::UUID());

  // Where the root is in the world. It arrives in the target scene without
  // a parent, so this becomes its local transform there.
  glm::mat4 root_world = source_scene->GetWorldMatrix(entity.handle());

  // Remove entities from source scene
  {
    entt::entity root_handle = entity.handle();
    // Unlink root from its parent in the source scene if any
    if (source_scene->HasComponent<TreeComponent>(root_handle)) {
      auto& tree = source_scene->GetComponent<TreeComponent>(root_handle);
      if (tree.parent != entt::null) {
        source_scene->UnlinkEntities(tree.parent, root_handle);
      }
    }

    // RemoveEntity queues the root + all children recursively, then
    // ProcessDestroyQueue handles physics body destruction, urkern::UUID map
    // removal, hierarchy removal, and registry destruction.
    source_scene->RemoveEntity(Entity{root_handle, source_scene});
    source_scene->ProcessDestroyQueue();
  }

  // Recreate entities in target scene
  Entity new_root{entt::null, target_scene};
  std::unordered_map<urkern::UUID, entt::entity> uuid_to_new_handle;

  for (size_t i = 0; i < entity_list.size(); ++i) {
    auto& data = entity_list[i];
    Entity new_entity =
        target_scene->CreateEntityWithUUID(data.uuid, data.name);
    uuid_to_new_handle[data.uuid] = new_entity.handle();

    // Restore tags
    auto& tag_comp = new_entity.GetComponent<TagComponent>();
    tag_comp.tags = data.tags;

    // Deserialize components
    ComponentRegistry::DeserializeAll(new_entity, data.components,
                                      target_scene);

    if (i == 0) {
      target_scene->SetWorldMatrix(new_entity.handle(), root_world);
      new_root = new_entity;
    }

    // Restore parent-child link
    if (!data.parent_uuid.IsNil()) {
      auto parent_it = uuid_to_new_handle.find(data.parent_uuid);
      if (parent_it != uuid_to_new_handle.end()) {
        target_scene->LinkEntities(parent_it->second, new_entity.handle(),
                                   false);
      }
    }
  }

  return new_root;
}

}  // namespace wiesel