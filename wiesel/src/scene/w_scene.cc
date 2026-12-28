//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "scene/w_scene.h"

#include <rendering/w_sprite.h>
#include <rendering/w_sprite_asset.h>
#include <nlohmann/json.hpp>
#include <ranges>
#include "input/w_input.h"

#include <RmlUi/Core.h>
#include "ai/w_agent_controller.h"
#include "animation/w_animation.h"
#include "asset/w_asset_manager.h"
#include "asset/w_asset_registry.h"
#include "audio/w_audio.h"
#include "behavior/w_behavior.h"
#include "cursor/w_cursor.h"
#include "events/w_keyevents.h"
#include "events/w_mouseevents.h"
#include "math/w_math.h"
#include "rendering/features/w_canvas_feature.h"
#include "rendering/w_camera.h"
#include "rendering/w_mesh_renderer.h"
#include "rendering/w_render_feature.h"
#include "rendering/w_renderer.h"
#include "scene/w_entity.h"
#include "scene/w_lights.h"
#include "script/mono/w_monobehavior.h"
#include "systems/w_agent_system.h"
#include "systems/w_animation_system.h"
#include "systems/w_audio_listener_system.h"
#include "systems/w_audio_source_system.h"
#include "systems/w_behavior_system.h"
#include "systems/w_camera_system.h"
#include "systems/w_canvas_system.h"
#include "systems/w_character_controller_system.h"
#include "systems/w_light_system.h"
#include "systems/w_particle_system.h"
#include "systems/w_physics_system.h"
#include "systems/w_replication_sync_system.h"
#include "systems/w_skinned_mesh_system.h"
#include "systems/w_transform_system.h"
#include "systems/w_ui_document_system.h"
#include "ui/w_ui_document.h"
#include "ui/w_ui_manager.h"
#include "util/w_keycodes.h"
#include "w_engine.h"

namespace wiesel {
class PipelineRecreatedEvent;

Scene::Scene() {
  current_camera_ = std::make_shared<CameraData>();
  physics_world_ = std::make_unique<PhysicsWorld>(this);

  // Register built-in systems
  AddSystem<AudioListenerSystem>();
  AddSystem<PhysicsBodySystem>();
  AddSystem<BehaviorSystem>();
  AddSystem<AgentSystem>();
  AddSystem<AudioSourceSystem>();
  AddSystem<CharacterControllerSystem>();
  AddSystem<PhysicsSimulationSystem>();
  AddSystem<ReplicationSyncSystem>();
  AddSystem<TransformSystem>();
  AddSystem<ParticleSystem>();
  AddSystem<LightSystem>();
  AddSystem<SkinnedMeshSystem>();
  AddSystem<AnimationSystem>();
  AddSystem<LateBehaviorSystem>();
  AddSystem<CameraSystem>();
  AddSystem<UIDocumentSystem>();
}

Scene::~Scene() {
  EndBehaviors();
  // Clear camera render graphs and resource pools.
  auto camera_view = registry_.view<CameraComponent>();
  for (entt::entity entity : camera_view) {
    auto& camera = registry_.get<CameraComponent>(entity);
    camera.render_graph = nullptr;
    camera.resource_pool.Clear();
    camera.render_pipeline = nullptr;
  }

  skybox_ = nullptr;
  default_skybox_ = nullptr;
  current_camera_ = nullptr;
}

std::shared_ptr<Skybox> Scene::GetSkybox() {
  if (skybox_) {
    return skybox_;
  }
  return default_skybox_;
}

void Scene::SetCursorSetAsset(AssetHandle handle) {
  cursor_set_asset_ = handle;
  if (Engine::has_cursor_manager()) {
    Engine::cursor_manager().SetCursorSet(handle);
  }
}

void Scene::SetSkyboxAsset(AssetHandle handle) {
  skybox_asset_ = handle;
  skybox_ = nullptr;

  // Headless the scene only remembers which skybox it has.
  auto renderer = Engine::renderer();
  if (!renderer) {
    return;
  }
  renderer->SetRecreateResources(true);
  if (!handle.IsValid()) {
    return;
  }

  auto& mgr = Engine::asset_manager();
  const auto* meta = mgr.GetMetadata(handle);
  if (!meta || meta->type != AssetType::Skybox) {
    return;
  }

  VfsFile file = Engine::vfs()->Open(meta->virtual_source_path);
  if (!file) {
    return;
  }

  try {
    std::string content((std::istreambuf_iterator<char>(file.Stream())),
                        std::istreambuf_iterator<char>());
    auto j = nlohmann::json::parse(content);

    std::string type = j.value("type", "");
    std::shared_ptr<Texture> tex;

    if (type == "panorama") {
      std::string source = j.value("source", "");
      if (!source.empty()) {
        tex = renderer->CreateCubemapTextureFromSingle(source, {}, {});
      }
    } else if (type == "cubemap") {
      if (j.contains("faces") && j["faces"].is_object()) {
        auto& f = j["faces"];
        std::array<std::string, 6> paths = {
            f.value("right", ""),  f.value("left", ""),  f.value("top", ""),
            f.value("bottom", ""), f.value("front", ""), f.value("back", ""),
        };
        tex = renderer->CreateCubemapTexture(paths, {}, {});
      }
    } else if (type == "cross") {
      std::string source = j.value("source", "");
      if (!source.empty()) {
        tex = renderer->CreateCubemapTextureFromSingle(source, {}, {});
      }
    }

    if (tex) {
      skybox_ = std::make_shared<Skybox>(tex);
      LOG_INFO("Loaded skybox asset: {}", meta->name);
    }
  } catch (const std::exception& e) {
    LOG_ERROR("Failed to load skybox asset: {}", e.what());
  }
}

void Scene::EnsureDefaultSkybox() {
  if (default_skybox_) {
    return;
  }
  auto renderer = Engine::renderer();
  if (!renderer) {
    return;
  }
  auto tex = renderer->CreateCubemapTextureFromSingle(
      "engine://textures/default_skybox.png", {}, {});
  if (tex) {
    default_skybox_ = std::make_shared<Skybox>(tex);
  }
}

Entity Scene::CreateEntity(const std::string& name) {
  return CreateEntityWithUUID(urkern::UUID::GenerateV4(), name);
}

Entity Scene::CreateEntityWithUUID(urkern::UUID uuid, const std::string& name) {
  if (!uuid.IsNil() && entities_.contains(uuid)) {
    // Two entities under one id would make every lookup by id return
    // whichever was created last. Seen in scenes saved while duplicating
    // still kept the original's id.
    LOG_WARN("Entity id {} is already in use, '{}' gets a new one",
             uuid.ToString(), name);
    uuid = urkern::UUID();
  }
  if (uuid.IsNil()) {
    uuid = urkern::UUID::GenerateV4();
  }
  Entity entity = {registry_.create(), this};
  entity.AddComponent<IdComponent>(uuid);
  entity.AddComponent<TransformComponent>();
  entity.AddComponent<TagComponent>(name.empty() ? "Entity" : name);

  entities_[uuid] = entity;
  scene_hierarchy_.push_back(entity);
  return entity;
}

void Scene::RemoveEntity(entt::entity entity) {
  // Skip if already queued
  if (!destroy_queued_.insert(entity).second) {
    return;
  }

  // Queue children recursively
  if (registry_.any_of<TreeComponent>(entity)) {
    auto& tree = registry_.get<TreeComponent>(entity);
    std::vector<entt::entity> children = tree.children;
    for (auto child : children) {
      RemoveEntity(Entity{child, this});
    }
  }

  destroy_queue_.push_back(entity);
}

entt::entity Scene::FindEntityByName(const std::string& name) {
  for (entt::entity entity : registry_.view<TagComponent>()) {
    if (registry_.get<TagComponent>(entity).name == name) {
      return entity;
    }
  }
  return entt::null;
}

entt::entity Scene::FindEntityByUUID(const urkern::UUID& uuid) {
  auto it = entities_.find(uuid);
  if (it != entities_.end()) {
    return it->second;
  }
  return entt::null;
}

std::vector<entt::entity> Scene::FindEntitiesByTag(const std::string& tag) {
  std::vector<entt::entity> result;
  for (entt::entity entity : registry_.view<TagComponent>()) {
    if (registry_.get<TagComponent>(entity).HasTag(tag)) {
      result.push_back(entity);
    }
  }
  return result;
}

void Scene::RequestAsset(AssetHandle handle) {
  if (!handle.IsValid()) {
    return;
  }
  // Deserializing a scene or a prefab requests every asset it references, and
  // that path is reachable with no asset system behind it, which a test harness
  // does on purpose. Tracking a dependency nothing will load is a no-op, not a
  // reason to dereference a null manager.
  if (!Engine::has_asset_manager()) {
    return;
  }
  if (!Engine::asset_manager().HasAsset(handle)) {
    return;
  }

  // Only track asset types that have a registered loader
  const AssetMetadata* meta = Engine::asset_manager().GetMetadata(handle);
  if (!meta || !AssetRegistry::HasLoader(meta->type)) {
    return;
  }

  // Avoid duplicates
  for (AssetHandle& h : requested_assets_) {
    if (h == handle) {
      return;
    }
  }
  requested_assets_.push_back(handle);

  // Kick off async load if not already loaded
  auto state = Engine::asset_manager().GetLoadState(handle);
  if (state != AssetLoadState::Loaded && state != AssetLoadState::Loading) {
    Engine::asset_manager().LoadAsync(handle);
  }
}

bool Scene::AreAssetsReady() const {
  for (auto& handle : requested_assets_) {
    auto state = Engine::asset_manager().GetLoadState(handle);
    if (state != AssetLoadState::Loaded && state != AssetLoadState::Failed) {
      return false;
    }
  }
  return true;
}

float Scene::GetAssetLoadProgress() const {
  if (requested_assets_.empty()) {
    return 1.0f;
  }
  float total = 0.0f;
  for (auto& handle : requested_assets_) {
    auto state = Engine::asset_manager().GetLoadState(handle);
    if (state == AssetLoadState::Loaded || state == AssetLoadState::Failed) {
      total += 1.0f;
    } else {
      // Use sub-progress for assets currently loading
      const auto* meta = Engine::asset_manager().GetMetadata(handle);
      if (meta) {
        total += meta->load_progress.load();
      }
    }
  }
  return total / static_cast<float>(requested_assets_.size());
}

void Scene::ClearRequestedAssets() {
  requested_assets_.clear();
}

void Scene::AddSystem(std::unique_ptr<ISystem> system) {
  int priority = system->GetPriority();
  auto it = std::ranges::find_if(systems_, [priority](const auto& s) {
    return s->GetPriority() > priority;
  });
  systems_.insert(it, std::move(system));
}

void Scene::OnUpdate(float_t delta_time) {
  PROFILE_ZONE_SCOPED();
  bool headless = Engine::properties().headless;
  for (auto& system : systems_) {
    if (first_update_ && !system->RunOnFirstUpdate()) {
      continue;
    }
    if (headless && !system->RunHeadless()) {
      continue;
    }
    system->Update(*this, delta_time);
  }

  if (!first_update_) [[likely]] {
    // UI events
    ui_event_system_.Update(*this, delta_time);
  } else {
    first_update_ = false;
  }
}

void Scene::OnUpdateEditor(float_t delta_time) {
  PROFILE_ZONE_SCOPED();
  // Only run systems marked as editor-safe.
  for (auto& system : systems_) {
    if (!system->RunInEditor()) {
      continue;
    }
    system->Update(*this, delta_time);
  }
}

void Scene::OnEvent(Event& event) {
  PROFILE_ZONE_SCOPED_N("Scene::OnEvent");
  // F8: Toggle RmlUi debugger on the first visible UIDocument context
  if (event.GetEventType() == KeyPressedEvent::GetStaticType()) {
    auto& key = static_cast<KeyPressedEvent&>(event);
    if (key.GetKeyCode() == KeyF8) {
      for (auto entity : registry_.view<UIDocumentComponent>()) {
        auto& doc = registry_.get<UIDocumentComponent>(entity);
        auto* rt = registry_.try_get<UIDocumentRuntime>(entity);
        if (rt && rt->rml_context && doc.visible) {
          Engine::ui_manager().ToggleDebugger(rt->rml_context);
          break;
        }
      }
    }
  }

  // Forward scroll events to the focused RmlUi document.
  if (event.GetEventType() == MouseScrolledEvent::GetStaticType()) {
    auto& scroll = static_cast<MouseScrolledEvent&>(event);
    if (ui_event_system_.ProcessMouseScroll(*this, scroll.GetYOffset())) {
      event.handled_ = true;
      return;
    }
  }

  // Forward key events to the focused RmlUi document.
  // Only consume events if RmlUi has an actual text input focused.
  if (ui_event_system_.HasRmlFocus()) {
    bool consume = ui_event_system_.HasRmlTextInputFocus(*this);

    if (event.GetEventType() == KeyPressedEvent::GetStaticType()) {
      auto& key = static_cast<KeyPressedEvent&>(event);
      ui_event_system_.ProcessKeyDown(*this, key.GetKeyCode(), 0);
      if (consume) {
        event.handled_ = true;
        return;
      }
    }
    if (event.GetEventType() == KeyReleasedEvent::GetStaticType()) {
      auto& key = static_cast<KeyReleasedEvent&>(event);
      ui_event_system_.ProcessKeyUp(*this, key.GetKeyCode(), 0);
      // Never consume releases so held keys get properly released
    }
    if (event.GetEventType() == KeyTypedEvent::GetStaticType()) {
      auto& typed = static_cast<KeyTypedEvent&>(event);
      std::string text(1, static_cast<char>(typed.GetKeyCode()));
      ui_event_system_.ProcessTextInput(*this, text);
      if (consume) {
        event.handled_ = true;
        return;
      }
    }
  }

  for (const auto& entity : registry_.view<BehaviorsComponent>()) {
    auto& component = registry_.get<BehaviorsComponent>(entity);
    component.OnEvent(event);
  }
}

glm::mat4 Scene::GetWorldMatrix(entt::entity entity) const {
  glm::mat4 world(1.0f);
  // Parents are few levels deep, so walking up is cheap.
  for (entt::entity current = entity; current != entt::null;) {
    if (const auto* transform =
            registry_.try_get<TransformComponent>(current)) {
      world = transform->GetLocalMatrix() * world;
    }
    const auto* tree = registry_.try_get<TreeComponent>(current);
    current = tree ? tree->parent : entt::entity{entt::null};
  }
  return world;
}

void Scene::SetWorldMatrix(entt::entity entity, const glm::mat4& world) {
  auto* transform = registry_.try_get<TransformComponent>(entity);
  if (!transform) {
    return;
  }
  const auto* tree = registry_.try_get<TreeComponent>(entity);
  entt::entity parent = tree ? tree->parent : entt::entity{entt::null};
  if (parent == entt::null) {
    transform->SetLocalMatrix(world);
    return;
  }
  glm::mat4 parent_world = GetWorldMatrix(parent);
  if (std::abs(glm::determinant(parent_world)) < 1e-12f) {
    // A parent scaled to nothing has no inside to be placed in.
    return;
  }
  transform->SetLocalMatrix(glm::inverse(parent_world) * world);
}

void Scene::LinkEntities(entt::entity parent, entt::entity child,
                         bool convert_to_local) {
  entt::entity loop_entity = parent;
  while (loop_entity != entt::null) {
    if (loop_entity == child) {
      return;
    }
    if (!registry_.any_of<TreeComponent>(loop_entity)) {
      break;
    }
    auto& tree = registry_.get_or_emplace<TreeComponent>(loop_entity);
    loop_entity = tree.parent;
  }
  // Where the child is before anything changes.
  glm::mat4 world = convert_to_local ? GetWorldMatrix(child) : glm::mat4(1.0f);

  auto& parent_tree = registry_.get_or_emplace<TreeComponent>(parent);
  auto& child_tree = registry_.get_or_emplace<TreeComponent>(child);
  if (child_tree.parent != entt::null) {
    auto& old_tree = registry_.get_or_emplace<TreeComponent>(child_tree.parent);
    std::erase(old_tree.children, child);
  }
  parent_tree.children.push_back(child);
  child_tree.parent = parent;

  if (convert_to_local) {
    SetWorldMatrix(child, world);
  } else if (auto* transform = registry_.try_get<TransformComponent>(child)) {
    // Its world matrix changed with its parent all the same.
    transform->MarkChanged();
  }
}

void Scene::UnlinkEntities(entt::entity parent, entt::entity child) {
  auto& parent_tree = registry_.get_or_emplace<TreeComponent>(parent);
  auto& child_tree = registry_.get_or_emplace<TreeComponent>(child);
  if (child_tree.parent == entt::null) {
    return;
  }
  glm::mat4 world = GetWorldMatrix(child);
  std::erase(parent_tree.children, child);
  child_tree.parent = entt::null;
  SetWorldMatrix(child, world);
}

static entt::entity ParentOf(const entt::registry& registry,
                             entt::entity entity) {
  const TreeComponent* tree = registry.try_get<TreeComponent>(entity);
  return tree ? tree->parent : entt::entity{entt::null};
}

bool Scene::PlaceEntity(entt::entity entity, entt::entity anchor,
                        EntityPlacement placement) {
  if (entity == anchor || !registry_.valid(entity) ||
      !registry_.valid(anchor)) {
    return false;
  }
  bool as_child = placement == EntityPlacement::FirstChild ||
                  placement == EntityPlacement::LastChild;
  entt::entity parent = as_child ? anchor : ParentOf(registry_, anchor);
  for (entt::entity up = parent; up != entt::null;
       up = ParentOf(registry_, up)) {
    if (up == entity) {
      return false;
    }
  }

  entt::entity old_parent = ParentOf(registry_, entity);
  if (old_parent != parent) {
    if (parent != entt::null) {
      // Takes it off its old parent first.
      LinkEntities(parent, entity);
    } else {
      UnlinkEntities(old_parent, entity);
    }
  }

  // A parent's child list orders its children. Roots are ordered by where
  // they sit in the scene's list of all entities.
  std::vector<entt::entity>& siblings =
      parent != entt::null ? registry_.get<TreeComponent>(parent).children
                           : scene_hierarchy_;
  std::erase(siblings, entity);
  auto position = siblings.end();
  if (placement == EntityPlacement::FirstChild) {
    position = siblings.begin();
  } else if (placement != EntityPlacement::LastChild) {
    position = std::ranges::find(siblings, anchor);
    if (placement == EntityPlacement::After && position != siblings.end()) {
      ++position;
    }
  }
  siblings.insert(position, entity);
  return true;
}

EntityPlace Scene::GetEntityPlace(entt::entity entity) const {
  EntityPlace place;
  place.parent = ParentOf(registry_, entity);
  if (place.parent != entt::null) {
    const std::vector<entt::entity>& siblings =
        registry_.get<TreeComponent>(place.parent).children;
    auto it = std::ranges::find(siblings, entity);
    if (it != siblings.end()) {
      if (it != siblings.begin()) {
        place.previous = *(it - 1);
      }
      if (it + 1 != siblings.end()) {
        place.next = *(it + 1);
      }
    }
    return place;
  }

  // Its siblings are the other roots: what has no parent in the scene's list.
  bool passed = false;
  for (entt::entity other : scene_hierarchy_) {
    if (other == entity) {
      passed = true;
      continue;
    }
    if (ParentOf(registry_, other) != entt::null) {
      continue;
    }
    if (passed) {
      place.next = other;
      break;
    }
    place.previous = other;
  }
  return place;
}

bool Scene::PlaceEntity(entt::entity entity, const EntityPlace& place) {
  // A sibling pins down the parent and the position at once.
  if (registry_.valid(place.next)) {
    return PlaceEntity(entity, place.next, EntityPlacement::Before);
  }
  if (registry_.valid(place.previous)) {
    return PlaceEntity(entity, place.previous, EntityPlacement::After);
  }
  if (registry_.valid(place.parent)) {
    return PlaceEntity(entity, place.parent, EntityPlacement::LastChild);
  }
  // It was the only root, so there is nothing to order it against.
  if (!registry_.valid(entity)) {
    return false;
  }
  entt::entity parent = ParentOf(registry_, entity);
  if (parent != entt::null) {
    UnlinkEntities(parent, entity);
  }
  return true;
}

void Scene::ProcessDestroyQueue() {
  PROFILE_ZONE_SCOPED();
  if (destroy_queue_.empty()) {
    return;
  }

  // Before anything is gone. What they destroy joins the queue and is told
  // too.
  for (size_t i = 0; i < destroy_queue_.size(); i++) {
    entt::entity handle = destroy_queue_[i];
    if (!registry_.valid(handle)) {
      continue;
    }
    if (auto* behaviors = registry_.try_get<BehaviorsComponent>(handle)) {
      behaviors->End();
    }
  }

  // Swap to local copy so new removals during cleanup don't corrupt iteration
  std::vector<entt::entity> queue;
  queue.swap(destroy_queue_);
  std::unordered_set<entt::entity> removed;
  removed.swap(destroy_queued_);
  auto is_removed = [&removed](entt::entity entity) {
    return removed.contains(entity);
  };

  // Unlink in one pass per list instead of one erase per entity, which is
  // what made clearing a crowd quadratic. Parents that go too are pruned as
  // well: their own destroy callbacks may still walk their children.
  std::unordered_set<entt::entity> parents;
  for (entt::entity handle : queue) {
    if (!registry_.valid(handle) || !registry_.any_of<TreeComponent>(handle)) {
      continue;
    }
    entt::entity parent = registry_.get<TreeComponent>(handle).parent;
    if (parent != entt::null && registry_.valid(parent) &&
        registry_.any_of<TreeComponent>(parent)) {
      parents.insert(parent);
    }
  }
  for (entt::entity parent : parents) {
    std::erase_if(registry_.get<TreeComponent>(parent).children, is_removed);
  }
  std::erase_if(scene_hierarchy_, is_removed);

  for (entt::entity handle : queue) {
    if (!registry_.valid(handle)) {
      continue;
    }
    if (registry_.any_of<IdComponent>(handle)) {
      entities_.erase(registry_.get<IdComponent>(handle).Id);
    }
    physics_world_->DestroyBody(handle);
    registry_.destroy(handle);
  }
}

void Scene::FitCameras(const glm::vec2& size) {
  // A fixed resolution does not follow the window, and a window without a
  // size is minimized.
  if ((render_resolution_.x > 0 && render_resolution_.y > 0) || size.x <= 0 ||
      size.y <= 0) {
    return;
  }
  for (auto [entity, camera] : registry_.view<CameraComponent>().each()) {
    if (camera.viewport_size != size) {
      camera.viewport_size = size;
      camera.aspect_ratio = size.x / size.y;
      camera.view_changed = true;
    }
  }
}

void Scene::EndBehaviors() {
  auto view = registry_.view<BehaviorsComponent>();
  std::vector<entt::entity> entities(view.begin(), view.end());
  for (entt::entity handle : entities) {
    if (!registry_.valid(handle)) {
      continue;
    }
    if (auto* behaviors = registry_.try_get<BehaviorsComponent>(handle)) {
      behaviors->End();
    }
  }
}

void Scene::ResetPhysicsWorld() {
  glm::vec3 gravity = physics_world_->GetGravity();
  physics_world_.reset();
  physics_world_ = std::make_unique<PhysicsWorld>(this);
  physics_world_->SetGravity(gravity);
}

void Scene::ResetScriptStates() {
  for (const auto& entity : registry_.view<BehaviorsComponent>()) {
    auto& component = registry_.get<BehaviorsComponent>(entity);
    for (auto& [name, behavior] : component.behaviors_) {
      if (auto* mono = dynamic_cast<MonoBehavior*>(behavior.get())) {
        if (auto* instance = mono->script_instance()) {
          instance->ResetStartState();
        }
      }
    }
  }
}

void Scene::SetRenderPipeline(entt::entity camera_entity,
                              std::shared_ptr<RenderPipeline> pipeline) {
  auto& camera = registry_.get<CameraComponent>(camera_entity);
  camera.render_pipeline = std::move(pipeline);
  camera.resource_pool.Clear();
  camera.resource_pipeline_version = 0;  // force rebuild on next render
}

void MultiScene::SetSceneIndex(uint8_t index) {
  Engine::renderer()->SetCurrentSceneIndex(index);
}

Entity Scene::InstantiateModel(AssetHandle model_handle,
                               const std::string& name) {
  auto model_data = Engine::asset_manager().GetOrStartLoad<Model>(model_handle);
  if (!model_data) {
    LOG_ERROR("InstantiateModel: failed to load model");
    return Entity{entt::null, this};
  }

  const auto& hierarchy = model_data->node_hierarchy;
  if (hierarchy.nodes.empty()) {
    LOG_ERROR("InstantiateModel: model has no nodes");
    return Entity{entt::null, this};
  }

  // Create one entity per node in the hierarchy
  std::vector<entt::entity> node_entities(
      hierarchy.nodes.size(), static_cast<entt::entity>(entt::null));

  for (int32_t i = 0; i < static_cast<int32_t>(hierarchy.nodes.size()); i++) {
    const auto& node = hierarchy.nodes[i];
    std::string node_name = node.name;
    if (node_name.empty()) {
      node_name = "Node_" + std::to_string(i);
    }
    // Use the provided name for the root node
    if (i == hierarchy.root_index && !name.empty()) {
      node_name = name;
    }

    Entity entity = CreateEntity(node_name);
    node_entities[i] = entity.handle();

    // Apply each node's local transform. Skip the root node - its transform
    // is the FBX axis conversion (bone matrices already include it via the
    // hierarchy). For direct children of root, rotate their position by root's
    // rotation so they end up in the correct world position.
    if (i != hierarchy.root_index) {
      auto& tc = entity.GetComponent<TransformComponent>();
      glm::vec3 pos, scale, skew;
      glm::quat rot;
      glm::vec4 persp;
      if (glm::decompose(node.local_transform, scale, rot, pos, skew, persp)) {
        if (node.parent_index == hierarchy.root_index) {
          glm::mat3 root_rot =
              glm::mat3(hierarchy.nodes[hierarchy.root_index].local_transform);
          pos = root_rot * pos;
        }
        tc.SetPosition(pos);
        tc.SetRotation(math::QuatToEuler(rot));
        tc.SetScale(scale);
      }
    }

    // Add mesh components. If a node has multiple meshes, create child
    // entities for each additional mesh (entt allows one component per type).
    for (size_t mi = 0; mi < node.mesh_indices.size(); mi++) {
      int32_t mesh_idx = node.mesh_indices[mi];
      if (mesh_idx < 0 ||
          mesh_idx >= static_cast<int32_t>(model_data->meshes.size())) {
        continue;
      }

      Entity mesh_entity = entity;
      if (mi > 0) {
        std::string mesh_name = node_name + "_mesh" + std::to_string(mi);
        mesh_entity = CreateEntity(mesh_name);
        LinkEntities(entity.handle(), mesh_entity.handle(), false);
      }

      auto& mesh = model_data->meshes[mesh_idx];
      if (model_data->has_skeleton) {
        auto& smr = mesh_entity.AddComponent<SkinnedMeshRendererComponent>();
        smr.model_handle = model_handle;
        smr.mesh_index = mesh_idx;
        if (mesh->material_handle.IsValid()) {
          smr.material_handle = mesh->material_handle;
        }
      } else {
        auto& mr = mesh_entity.AddComponent<MeshRendererComponent>();
        mr.model_handle = model_handle;
        mr.mesh_index = mesh_idx;
        if (mesh->material_handle.IsValid()) {
          mr.material_handle = mesh->material_handle;
        }
      }
    }

    // Add camera components for matching nodes
    for (const auto& cam : model_data->imported_cameras) {
      if (cam.node_name == node.name) {
        auto& cc = entity.AddComponent<CameraComponent>();
        cc.field_of_view = cam.fov;
        cc.near_plane = cam.near_plane;
        cc.far_plane = cam.far_plane;
        if (cam.aspect_ratio > 0.0f) {
          cc.aspect_ratio = cam.aspect_ratio;
        }
        cc.enabled = false;

        // Compute camera rotation from look_at/up vectors. The node's rotation
        // plus the root's axis conversion give the full world orientation.
        auto& tc = entity.GetComponent<TransformComponent>();
        glm::vec3 p, s, sk;
        glm::quat node_rot;
        glm::vec4 pr;
        glm::decompose(node.local_transform, s, node_rot, p, sk, pr);
        // Include root rotation for nodes that are direct children of root
        if (node.parent_index == hierarchy.root_index) {
          glm::quat root_rot = glm::quat_cast(
              glm::mat3(hierarchy.nodes[hierarchy.root_index].local_transform));
          node_rot = root_rot * node_rot;
        }

        glm::vec3 world_forward = glm::normalize(-(node_rot * cam.look_at));
        glm::vec3 world_up = glm::normalize(node_rot * cam.up);
        glm::vec3 right = glm::normalize(glm::cross(world_up, world_forward));
        world_up = glm::cross(world_forward, right);

        // Columns: X=right, Y=up, Z=forward matches our camera convention
        glm::mat3 cam_rot(right, world_up, world_forward);
        glm::quat cam_quat = glm::quat_cast(cam_rot);
        tc.SetRotation(math::QuatToEuler(cam_quat));

        break;
      }
    }

    // Add light components for matching nodes
    for (const auto& light : model_data->imported_lights) {
      if (light.node_name == node.name) {
        if (light.type == Model::ImportedLight::Type::Directional) {
          auto& lc = entity.AddComponent<LightDirectComponent>();
          lc.light_data.base.color = light.color;
          lc.light_data.base.density = light.intensity;
        } else if (light.type == Model::ImportedLight::Type::Point ||
                   light.type == Model::ImportedLight::Type::Spot) {
          auto& lc = entity.AddComponent<LightPointComponent>();
          lc.light_data.base.color = light.color;
          lc.light_data.base.density = light.intensity;
          lc.light_data.constant = light.attenuation_constant;
          lc.light_data.linear = light.attenuation_linear;
          lc.light_data.exp = light.attenuation_quadratic;
        }
        break;
      }
    }

    // Link to parent
    if (node.parent_index >= 0 &&
        node.parent_index < static_cast<int32_t>(node_entities.size()) &&
        node_entities[node.parent_index] != entt::null) {
      LinkEntities(node_entities[node.parent_index], entity.handle(), false);
    }
  }

  entt::entity root = node_entities[hierarchy.root_index];

  // For skeletal models: add AnimatorComponent on the root, and set
  // skeleton_root on all SkinnedMeshRendererComponents
  if (model_data->has_skeleton) {
    // Set skeleton_root on all skinned meshes that reference this model
    int skinned_count = 0;
    for (auto e : registry_.view<SkinnedMeshRendererComponent>()) {
      auto& smr = registry_.get<SkinnedMeshRendererComponent>(e);
      if (smr.model_handle == model_handle && smr.skeleton_root == entt::null) {
        smr.skeleton_root = root;
        skinned_count++;
      }
    }
  }

  return Entity{root, this};
}

}  // namespace wiesel