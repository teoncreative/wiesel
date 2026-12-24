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

#include "asset/w_asset_handle.h"
#include "scene/w_entity.h"
#include "w_anim_controller_edit.h"
#include "w_anim_controller_properties.h"
#include "w_anim_graph_delegate.h"
#include "w_asset_window.h"

namespace wiesel::editor {

// Window for .wanimcontroller assets: the layers, constraints and parameters
// on the left, the states of the selected layer as a graph in the middle and
// the settings of what is selected on the right. Opens when a controller is
// double-clicked in the asset browser.
//
// Works on a copy. What changes is stored as a new object once per frame, so
// that the animators in the scene follow along.
class AnimControllerEditor {
 public:
  void Open(AssetHandle handle);

  // True while the window has keyboard focus, so the editor can leave undo
  // and save shortcuts to it.
  bool IsFocused() const { return open_ && focused_; }

  void Render();

 private:
  // Closes, asking first when there are unsaved changes.
  void RequestClose();
  void CloseNow();
  // Takes over a controller as it is in its file.
  void Load(std::shared_ptr<const AnimationController> controller);
  // Notices when the asset was loaded again or unloaded.
  void FollowAsset();
  void Store(std::shared_ptr<AnimationController> controller);
  void Save();
  void Apply(AssetWindowAction action);

  void SelectLayer(size_t index);
  // Looks up who plays the controller, and the bones of the preview model.
  void FindPreview();

  // Each returns whether it changed the controller.
  bool RenderLayers();
  bool RenderConstraints();
  bool RenderParameters();
  bool RenderProperties();
  void RenderPreviewBar();
  void RenderGraph();
  void RenderConfirmClose();

  bool open_ = false;
  bool focused_ = false;
  AssetHandle handle_;
  ControllerDraft draft_;
  // What the asset manager has.
  std::shared_ptr<const AnimationController> published_;

  // Asked to close, or to open another one, with unsaved changes.
  bool confirm_close_ = false;
  AssetHandle pending_open_;

  AnimGraphDelegate graph_delegate_;
  NodeGraphEditor graph_editor_;
  size_t layer_ = 0;
  // Shown instead of the layer while nothing in the graph is selected.
  int constraint_ = -1;
  BlendFieldState blend_;
  int blend_state_ = -1;

  // The entities in the open scenes that use the controller, and which of
  // them is watched. Its player is null while it does not play.
  std::vector<EntityRef> users_;
  EntityRef watched_;
  const AnimationPlayer* player_ = nullptr;
  // The model bones are picked from. The one of the watched entity, unless
  // another one was chosen.
  AssetHandle preview_model_;
  AssetHandle chosen_model_;
  std::weak_ptr<const Model> rig_model_;
  RigNodes rig_;
};

}  // namespace wiesel::editor
