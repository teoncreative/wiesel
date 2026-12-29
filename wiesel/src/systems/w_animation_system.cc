//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "systems/w_animation_system.h"

#include "animation/w_animation_clip_asset.h"
#include "animation/w_property_curve_eval.h"
#include "asset/w_asset_manager.h"
#include "math/w_math.h"
#include "rendering/w_mesh.h"
#include "rendering/w_mesh_renderer.h"
#include "rendering/w_sprite.h"
#include "scene/w_scene.h"
#include "systems/w_transform_system.h"
#include "w_engine.h"

namespace wiesel {

SkeletalAnimRuntime* AnimationSystem::EnsureSkeletalRuntime(
    entt::registry& registry, entt::entity entity) {
  if (auto* existing = registry.try_get<SkeletalAnimRuntime>(entity)) {
    return existing;
  }
  for (auto smr_entity : registry.view<SkinnedMeshRendererComponent>()) {
    auto& smr = registry.get<SkinnedMeshRendererComponent>(smr_entity);
    if (smr.skeleton_root == entity && smr.model_handle.IsValid()) {
      auto& skel = registry.emplace<SkeletalAnimRuntime>(entity);
      skel.SetModel(smr.model_handle);
      skel.SyncModel();
      return &skel;
    }
  }
  return nullptr;
}

namespace {

std::shared_ptr<const AnimClipAssetData> LoadedClip(AssetHandle handle) {
  if (!handle.IsValid()) {
    return nullptr;
  }
  AssetManager& assets = Engine::asset_manager();
  auto clip = assets.Get<AnimClipAssetData>(handle);
  if (!clip) {
    assets.LoadSync(handle);
    clip = assets.Get<AnimClipAssetData>(handle);
  }
  return clip;
}

// The curves of what weighs most in every layer. They are not blended.
void ApplyPropertyCurves(Scene& scene, entt::entity entity,
                         const AnimationPlayer& player) {
  for (size_t i = 0; i < player.controller()->layers.size(); i++) {
    if (player.LayerWeight(i) <= 0.0f) {
      continue;
    }
    AnimationPlayer::Playing heaviest;
    for (const AnimationPlayer::Playing& playing : player.PlayingClips(i)) {
      if (playing.weight > heaviest.weight) {
        heaviest = playing;
      }
    }
    // Once a motion is over its properties belong to the scripts again.
    if (heaviest.clip && !heaviest.over && heaviest.clip->HasPropertyCurves()) {
      EvaluatePropertyCurves(scene, entity, heaviest.clip->property_curves,
                             heaviest.time);
    }
  }
}

struct Attachment {
  entt::entity entity;
  entt::entity rig;
  int32_t node;
  int32_t depth;  // below the rig
};

// Whether anything was moved.
bool PlaceAttachments(Scene& scene) {
  entt::registry& registry = scene.GetRegistry();
  std::vector<Attachment> attachments;
  for (auto [entity, attachment] :
       registry.view<BoneAttachmentComponent>().each()) {
    if (!registry.all_of<TransformComponent>(entity)) {
      continue;
    }
    Attachment found{entity, entity, -1, 0};
    const SkeletalAnimRuntime* skel = nullptr;
    while (!skel) {
      auto* tree = registry.try_get<TreeComponent>(found.rig);
      if (!tree || !registry.valid(tree->parent)) {
        break;
      }
      found.rig = tree->parent;
      found.depth++;
      skel = registry.try_get<SkeletalAnimRuntime>(found.rig);
    }
    auto model =
        skel ? Engine::asset_manager().Get<Model>(skel->model_handle) : nullptr;
    found.node = model ? model->node_hierarchy.FindNode(attachment.bone) : -1;
    if (found.node >= 0 &&
        static_cast<size_t>(found.node) < skel->node_transforms.size()) {
      attachments.push_back(found);
    }
  }

  // Parents first, since what hangs on them is placed relative to them.
  std::sort(attachments.begin(), attachments.end(),
            [](const Attachment& a, const Attachment& b) {
              return a.depth < b.depth;
            });
  for (const Attachment& found : attachments) {
    const auto& skel = registry.get<SkeletalAnimRuntime>(found.rig);
    entt::entity parent = registry.get<TreeComponent>(found.entity).parent;
    glm::mat4 above = scene.GetWorldMatrix(parent);
    if (std::abs(glm::determinant(above)) < 1e-12f) {
      continue;
    }
    // Only place and turn. The entity keeps its own size, whatever the bones
    // and the entities in between are scaled by.
    NodeTransform local = NodeTransform::FromMatrix(
        glm::inverse(above) * scene.GetWorldMatrix(found.rig) *
        skel.node_transforms[found.node]);
    auto& transform = registry.get<TransformComponent>(found.entity);
    transform.SetPosition(local.position);
    transform.SetRotation(math::QuatToEuler(local.rotation));
  }
  return !attachments.empty();
}

}  // namespace

void AnimationSystem::Update(Scene& scene, float delta_time) {
  PROFILE_ZONE_SCOPED_N("AnimationSystem::Update");
  entt::registry& registry = scene.GetRegistry();
  AssetManager& assets = Engine::asset_manager();

  for (auto entity : registry.view<AnimatorComponent>()) {
    auto& animator = registry.get<AnimatorComponent>(entity);
    // Before the early outs: a rig can be posed by scripts with no clip
    // playing.
    SkeletalAnimRuntime* skel = EnsureSkeletalRuntime(registry, entity);
    if (!animator.controller_handle.IsValid()) {
      continue;
    }
    animator.player.SetController(
        assets.Get<AnimationController>(animator.controller_handle));
    if (!animator.playing || !animator.player.controller()) {
      continue;
    }
    if (registry.all_of<SpriteRendererComponent>(entity)) {
      static_cast<void>(registry.get_or_emplace<SpriteAnimRuntime>(entity));
    }

    animator.player.Advance(delta_time * animator.playback_speed, LoadedClip);
    ApplyPropertyCurves(scene, entity, animator.player);
    if (skel && skel->initialized) {
      if (auto model = assets.Get<Model>(skel->model_handle)) {
        skel->animated = skel->rest;
        animator.player.Evaluate(model, skel->animated);
        skel->pose_dirty = true;
      }
    }
  }

  // Also the rigs that no clip moves, when a script did. A target in the
  // world moves against its rig all the time, and cloth by itself.
  for (auto [entity, skel] : registry.view<SkeletalAnimRuntime>().each()) {
    if (!skel.initialized || (!skel.pose_dirty && skel.reach_targets.empty() &&
                              !skel.cloth.IsActive())) {
      continue;
    }
    if (auto model = assets.Get<Model>(skel.model_handle)) {
      auto* animator = registry.try_get<AnimatorComponent>(entity);
      skel.FinishPose(*model, animator ? &animator->player : nullptr,
                      scene.GetWorldMatrix(entity), delta_time);
    }
  }

  // What hangs on a bone, and everything below that, is drawn where the
  // bone is now and not where it was a frame ago.
  if (PlaceAttachments(scene)) {
    if (auto* transforms = scene.GetSystem<TransformSystem>()) {
      transforms->Update(scene, delta_time);
    }
  }
}

}  // namespace wiesel
