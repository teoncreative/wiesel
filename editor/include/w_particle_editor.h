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

#include <memory>
#include <string>
#include <vector>

#include "asset/w_asset_handle.h"
#include "particles/w_particle_effect.h"
#include "rendering/w_camera.h"
#include "scene/w_components.h"
#include "scene/w_scene.h"

namespace wiesel {
class ParticleEmitter;
}

namespace wiesel::editor {

// Editor panel for .wparticle assets: every module of the effect on the left,
// a live preview on the right. Opens when a .wparticle is double-clicked in
// the asset browser.
//
// Edits go straight into the loaded asset, so emitters in the open scene
// follow along. The preview is a scene of its own holding one emitter,
// rendered by a camera only this panel uses.
class ParticleEditor {
 public:
  ParticleEditor();
  ~ParticleEditor();

  void Open(AssetHandle handle);
  // Closes, asking first when there are unsaved changes.
  void RequestClose();
  // Drops everything without asking, GPU resources included.
  void Shutdown();

  bool IsOpen() const { return open_; }

  // True while the panel has keyboard focus, so the editor can leave undo
  // and save shortcuts to it.
  bool IsFocused() const { return open_ && focused_; }

  // Simulates the preview. Once per frame.
  void Update(float delta_time);
  // Draws the window.
  void Render();
  // Renders the preview scene to the preview camera's target. Call it where
  // the editor renders its other viewports.
  void RenderPreview();

 private:
  void CloseNow();
  void Save();
  // Puts the effect back to what is on disk. Undoable when asked.
  void Revert(bool undoable);

  // Undo works on whole-effect snapshots. An edit is committed once no
  // widget is being held, so one drag is one step.
  std::string Snapshot() const;
  void ApplySnapshot(const std::string& snapshot);
  void ResetHistory();
  void CommitEdit();
  void Undo();
  void Redo();

  void EnsurePreview();
  void DestroyPreview();
  ParticleEmitter* PreviewEmitter();
  void RestartPreview();
  uint64_t PreviewDroppedParticles();

  void RenderToolbar();
  bool RenderModules();
  void RenderPreviewPane();
  void RenderConfirmClose();

  bool RenderMain();
  bool RenderEmission();
  bool RenderShape();
  bool RenderVelocity();
  bool RenderForce();
  bool RenderDrag();
  bool RenderColorOverLifetime();
  bool RenderSizeOverLifetime();
  bool RenderRotationOverLifetime();
  bool RenderNoise();
  bool RenderCollision();
  bool RenderSubEmitters();
  bool RenderTextureSheet();
  bool RenderTrails();
  bool RenderRenderer();

  bool open_ = false;
  bool focused_ = false;
  bool dirty_ = false;
  AssetHandle handle_;
  std::shared_ptr<ParticleEffectData> effect_;

  // Asked to close, or to open another effect, with unsaved changes.
  bool confirm_close_ = false;
  AssetHandle pending_open_;

  std::string committed_;
  std::string saved_;
  std::vector<std::string> undo_stack_;
  std::vector<std::string> redo_stack_;
  bool edit_pending_ = false;

  // MultiScene keeps a reference to the vector, so the vector comes first.
  std::vector<std::unique_ptr<Scene>> preview_scenes_;
  std::unique_ptr<MultiScene> preview_multi_;
  entt::entity preview_entity_ = entt::null;
  CameraComponent camera_;
  TransformComponent camera_transform_;
  std::shared_ptr<RenderGraph> render_graph_;
  bool preview_visible_ = false;

  float orbit_yaw_ = 30.0f;
  float orbit_pitch_ = 20.0f;
  float orbit_distance_ = 7.0f;
  glm::vec3 orbit_target_{0.0f, 1.0f, 0.0f};

  float preview_speed_ = 1.0f;
  bool show_grid_ = true;
  // Replay effects that end, unless the user stopped the preview.
  bool auto_restart_ = true;
  bool stopped_by_user_ = false;
  float finished_time_ = 0.0f;
  // Carry the emitter around a circle, to judge world-space effects.
  bool move_emitter_ = false;
  float move_radius_ = 2.0f;
  float move_speed_ = 3.0f;
  float move_angle_ = 0.0f;
};

}  // namespace wiesel::editor
