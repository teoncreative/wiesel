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

#include "animation/w_animation_player.h"
#include "w_node_graph_editor.h"

namespace wiesel::editor {

// Shows the state machine of a layer as a graph: states are nodes and
// transitions links. The transitions from any state come out of a node of
// their own.
class AnimGraphDelegate : public INodeGraphDelegate {
 public:
  enum class Change {
    None,
    Layout,  // where the nodes are
    Data,
  };

  // The layer to show, by the next Render. `player` may be null and plays
  // the layer at `index`.
  void Bind(AnimationLayer& layer, size_t index, const AnimationPlayer* player);
  // Forgets the selection, for another layer or another controller.
  void Reset();
  // What was edited since the last call.
  Change TakeChange();

  // Editor ids, -1 for none.
  int selected_state() const { return selected_state_; }

  int selected_transition() const { return selected_transition_; }

  int GetNodeCount() const override;
  int GetNodeId(int index) const override;
  const char* GetNodeTitle(int node_id) const override;
  glm::vec2 GetNodePosition(int node_id) const override;
  void SetNodePosition(int node_id, glm::vec2 pos) override;
  bool HasInputPin(int node_id) const override;
  bool CanDeleteNode(int node_id) const override;
  unsigned int GetNodeTitleColor(int node_id) const override;
  unsigned int GetNodeOutline(int node_id) const override;
  void RenderNodeBody(int node_id) override;
  void RenderNodeMenu(int node_id) override;

  int GetLinkCount() const override;
  int GetLinkId(int index) const override;
  int GetLinkFromPin(int link_id) const override;
  int GetLinkToPin(int link_id) const override;
  unsigned int GetLinkColor(int link_id) const override;

  void OnLinkCreated(int from_node_id, int to_node_id) override;
  void OnLinkDeleted(int link_id) override;
  void OnNodeDeleted(int node_id) override;
  void OnAddNode(const std::string& type, glm::vec2 position) override;

  int GetAddableNodeTypeCount() const override;
  const char* GetAddableNodeType(int index) const override;
  const char* GetHint() const override;

  void OnNodeSelected(int node_id) override;
  void OnLinkSelected(int link_id) override;
  void OnSelectionCleared() override;

 private:
  int FindNodeByName(const std::string& name) const;

  AnimationLayer* layer_ = nullptr;
  size_t index_ = 0;
  const AnimationPlayer* player_ = nullptr;
  int playing_node_ = -1;
  // The asset has no place for this one, so it starts beside the states.
  std::optional<glm::vec2> any_state_position_;
  int selected_state_ = -1;
  int selected_transition_ = -1;
  Change change_ = Change::None;
};

// One line about what a motion plays.
std::string DescribeMotion(const Motion& motion);

}  // namespace wiesel::editor
