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

#include "animation/w_animation.h"
#include "animation/w_animation_clip_asset.h"
#include "animation/w_animation_controller_asset.h"
#include "animation/w_animator.h"
#include "animation/w_property_curve_eval.h"
#include "asset/w_asset_manager.h"
#include "rendering/w_mesh.h"
#include "rendering/w_mesh_renderer.h"
#include "rendering/w_renderer.h"
#include "rendering/w_sprite.h"
#include "scene/w_scene.h"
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

// Lays the script's bone rotations over the pose the animation produced and
// uploads the result. `node_transforms` holds the animated pose on entry.
void FinishSkeletalPose(SkeletalAnimRuntime& skel, const Model& model) {
  if (skel.bone_overrides.empty()) {
    skel.animated_node_transforms.clear();
  } else {
    skel.animated_node_transforms = skel.node_transforms;
    Animator::ApplyOverrides(model, skel.bone_overrides, skel.node_transforms,
                             skel.bone_matrices);
  }
  skel.pose_dirty = false;
  skel.UploadBones();
}

// A rig no clip posed this frame: its pose stays what it was, the rest pose
// or the last animated one, with the current bone rotations over it.
void RefreshIdlePose(SkeletalAnimRuntime& skel, const Model& model) {
  if (!skel.animated_node_transforms.empty()) {
    skel.node_transforms = skel.animated_node_transforms;
  }
  const NodeHierarchy& hierarchy = model.node_hierarchy;
  size_t count = std::min(hierarchy.nodes.size(), skel.node_transforms.size());
  for (size_t i = 0; i < count; i++) {
    int32_t bone = hierarchy.nodes[i].bone_index;
    if (bone >= 0 && static_cast<size_t>(bone) < skel.bone_matrices.size() &&
        static_cast<size_t>(bone) < model.skeleton.bones.size()) {
      skel.bone_matrices[bone] = skel.node_transforms[i] *
                                 model.skeleton.bones[bone].inverse_bind_matrix;
    }
  }
  FinishSkeletalPose(skel, model);
}

}  // namespace

void AnimationSystem::Update(Scene& scene, float delta_time) {
  PROFILE_ZONE_SCOPED_N("AnimationSystem::Update");
  entt::registry& registry = scene.GetRegistry();

  // --- Pass 1: Common (all AnimatorComponent entities) ---
  for (auto entity : registry.view<AnimatorComponent>()) {
    auto& animator = registry.get<AnimatorComponent>(entity);
    // Before the early outs: a rig can be posed by scripts with no clip
    // playing.
    EnsureSkeletalRuntime(registry, entity);
    if (!animator.playing || !animator.controller_handle.IsValid()) {
      continue;
    }

    // Emplace runtime components if missing
    bool has_sprite = registry.all_of<SpriteRendererComponent>(entity);

    if (has_sprite && !registry.all_of<SpriteAnimRuntime>(entity)) {
      registry.emplace<SpriteAnimRuntime>(entity);
    }

    // Load controller asset and init state machine
    auto controller_data = Engine::asset_manager().Get<AnimControllerAssetData>(
        animator.controller_handle);
    if (!controller_data || controller_data->IsEmpty()) {
      continue;
    }

    if (animator.state_machine.controller.IsEmpty()) {
      // Build state machine from controller asset
      animator.state_machine.controller.default_state =
          controller_data->default_state;
      for (const auto& state : controller_data->states) {
        AnimationState anim_state;
        anim_state.name = state.name;
        anim_state.clip_name = state.name;  // state machine uses name as key
        anim_state.speed = state.speed;
        anim_state.looping = true;
        animator.state_machine.controller.states.push_back(
            std::move(anim_state));
      }
      animator.state_machine.controller.transitions =
          controller_data->transitions;
      // Copy default parameters
      animator.state_machine.parameters.insert(
          controller_data->default_parameters.begin(),
          controller_data->default_parameters.end());
      animator.state_machine.EnsureDefaultState();
    }

    // Evaluate transitions
    std::string prev_state = animator.state_machine.current_state;
    std::string new_state = animator.state_machine.EvaluateTransitions();
    bool state_changed = !new_state.empty();

    // Resolve current state's clip
    const auto* current_state =
        controller_data->FindState(animator.state_machine.current_state);
    if (!current_state || !current_state->clip_handle.IsValid()) {
      continue;
    }

    auto clip_data = Engine::asset_manager().Get<AnimClipAssetData>(
        current_state->clip_handle);
    if (!clip_data) {
      // Try loading synchronously
      Engine::asset_manager().LoadSync(current_state->clip_handle);
      clip_data = Engine::asset_manager().Get<AnimClipAssetData>(
          current_state->clip_handle);
      if (!clip_data) {
        continue;
      }
    }

    // --- Pass 2: Skeletal ---
    bool has_skel_runtime = registry.all_of<SkeletalAnimRuntime>(entity);
    if (has_skel_runtime && clip_data->HasBoneChannels()) {
      auto& skel = registry.get<SkeletalAnimRuntime>(entity);

      AssetHandle skel_model_handle = skel.model_handle;

      const auto& model_data =
          Engine::asset_manager().GetOrStartLoad<Model>(skel_model_handle);
      if (!model_data) {
        continue;
      }

      // Handle transition -> crossfade setup
      if (state_changed) {
        // Find the transition to get blend_duration
        float blend_dur = 0.0f;
        for (const auto& trans : controller_data->transitions) {
          if (trans.to_state == new_state &&
              (trans.from_state.empty() || trans.from_state == prev_state)) {
            blend_dur = trans.blend_duration;
            break;
          }
        }

        if (blend_dur > 0.0f && !skel.bone_matrices.empty()) {
          skel.prev_bone_matrices = skel.bone_matrices;
          skel.prev_node_transforms = skel.animated_node_transforms.empty()
                                          ? skel.node_transforms
                                          : skel.animated_node_transforms;
          skel.prev_clip_time = animator.state_machine.state_time;
          skel.is_blending = true;
          skel.blend_duration = blend_dur;
          skel.blend_elapsed = 0.0f;
          skel.blend_weight = 0.0f;
        } else {
          skel.is_blending = false;
        }
      }

      // Advance state time
      float tps = clip_data->ticks_per_second;
      animator.state_machine.state_time +=
          delta_time * current_state->speed * animator.playback_speed * tps;
      if (clip_data->loop && clip_data->duration > 0.0f) {
        animator.state_machine.state_time =
            std::fmod(animator.state_machine.state_time, clip_data->duration);
        if (animator.state_machine.state_time < 0.0f) {
          animator.state_machine.state_time += clip_data->duration;
        }
      } else {
        animator.state_machine.state_time = glm::clamp(
            animator.state_machine.state_time, 0.0f, clip_data->duration);
      }

      // Build a temporary AnimationClip for Animator::Evaluate
      AnimationClip temp_clip;
      temp_clip.name = current_state->name;
      temp_clip.duration = clip_data->duration;
      temp_clip.ticks_per_second = clip_data->ticks_per_second;
      temp_clip.channels = clip_data->bone_channels;

      skel.max_bone_reach = clip_data->max_bone_reach;

      Animator::Evaluate(*model_data, temp_clip,
                         animator.state_machine.state_time, skel.bone_matrices,
                         skel.node_transforms);

      // Crossfade blending
      if (skel.is_blending) {
        skel.blend_elapsed += delta_time;
        skel.blend_weight =
            glm::clamp(skel.blend_elapsed / skel.blend_duration, 0.0f, 1.0f);

        // Blend node transforms and recompute bone matrices
        Animator::BlendAndSkin(*model_data, skel.prev_node_transforms,
                               skel.node_transforms, skel.blend_weight,
                               skel.bone_matrices, skel.node_transforms);

        if (skel.blend_weight >= 1.0f) {
          skel.is_blending = false;
        }
      }

      FinishSkeletalPose(skel, *model_data);
    }

    // --- Pass 3: Property curves (any WPROPERTY(Animatable) field) ---
    if (clip_data->HasPropertyCurves()) {
      // Advance property curve time (separate from skeletal state_time
      // because property curves may exist without bone channels)
      float prop_time = animator.state_machine.state_time;
      if (!clip_data->HasBoneChannels()) {
        // No bone channels - advance time here (skeletal pass didn't run)
        float tps = clip_data->ticks_per_second;
        animator.state_machine.state_time +=
            delta_time * current_state->speed * animator.playback_speed * tps;
        if (clip_data->loop && clip_data->duration > 0.0f) {
          animator.state_machine.state_time =
              std::fmod(animator.state_machine.state_time, clip_data->duration);
          if (animator.state_machine.state_time < 0.0f) {
            animator.state_machine.state_time += clip_data->duration;
          }
        } else {
          animator.state_machine.state_time = glm::clamp(
              animator.state_machine.state_time, 0.0f, clip_data->duration);
          if (animator.state_machine.state_time >= clip_data->duration &&
              !clip_data->loop) {
            animator.playing = false;
          }
        }
        prop_time = animator.state_machine.state_time;
      }

      EvaluatePropertyCurves(scene, entity, clip_data->property_curves,
                             prop_time);
    }
  }

  // Rigs whose bone rotations changed while no clip posed them.
  // Bone rotations from scripts ran headless on a real rig with a clip
  // playing: what hangs below a turned bone follows in the same frame.
  // TOCHECK: unrun on a rig with no clip playing, and nothing of it has
  // been drawn.
  for (auto [entity, skel] : registry.view<SkeletalAnimRuntime>().each()) {
    if (!skel.pose_dirty || skel.node_transforms.empty()) {
      continue;
    }
    auto model =
        Engine::asset_manager().GetOrStartLoad<Model>(skel.model_handle);
    if (model) {
      RefreshIdlePose(skel, *model);
    }
  }
}

}  // namespace wiesel