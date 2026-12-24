//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "w_node_graph_editor.h"

#include <imgui.h>
#include <imnodes.h>

#include "ui/w_ui_draw.h"

namespace wiesel::editor {

namespace {

// How far from the corner of the window the first nodes are put.
constexpr float kScrollMargin = 40.0f;

}  // namespace

NodeGraphEditor::NodeGraphEditor() {
  context_ = ImNodes::EditorContextCreate();
}

NodeGraphEditor::~NodeGraphEditor() {
  if (context_) {
    ImNodes::EditorContextFree(context_);
  }
}

void NodeGraphEditor::Reset() {
  seeded_nodes_.clear();
  drawn_links_.clear();
  ClearSelection();
  scroll_to_nodes_ = true;
}

void NodeGraphEditor::ClearSelection() {
  ImNodes::EditorContextSet(context_);
  ImNodes::ClearNodeSelection();
  ImNodes::ClearLinkSelection();
  link_to_select_ = -1;
  node_to_select_ = -1;
}

void NodeGraphEditor::SyncNodes(INodeGraphDelegate& delegate) {
  std::unordered_set<int> nodes;
  std::unordered_set<int> links;
  ImVec2 corner(FLT_MAX, FLT_MAX);
  for (int i = 0; i < delegate.GetNodeCount(); i++) {
    int node_id = delegate.GetNodeId(i);
    glm::vec2 pos = delegate.GetNodePosition(node_id);
    corner.x = std::min(corner.x, pos.x);
    corner.y = std::min(corner.y, pos.y);
    nodes.insert(node_id);
    if (seeded_nodes_.insert(node_id).second || reload_positions_) {
      ImNodes::SetNodeGridSpacePos(node_id, ImVec2(pos.x, pos.y));
    }
  }
  reload_positions_ = false;
  for (int i = 0; i < delegate.GetLinkCount(); i++) {
    links.insert(delegate.GetLinkId(i));
  }
  // imnodes keeps what is gone in its selection.
  auto is_gone_from = [](const std::unordered_set<int>& now) {
    return [&now](int id) { return !now.contains(id); };
  };
  if (std::erase_if(seeded_nodes_, is_gone_from(nodes)) > 0) {
    ImNodes::ClearNodeSelection();
  }
  if (std::erase_if(drawn_links_, is_gone_from(links)) > 0) {
    ImNodes::ClearLinkSelection();
  }
  if (scroll_to_nodes_ && !nodes.empty()) {
    scroll_to_nodes_ = false;
    ImNodes::EditorContextResetPanning(
        ImVec2(kScrollMargin - corner.x, kScrollMargin - corner.y));
  }
}

void NodeGraphEditor::Render(INodeGraphDelegate& delegate) {
  ImNodes::EditorContextSet(context_);

  // Apply theme colors matching the editor
  ImVec4* imgui_colors = ImGui::GetStyle().Colors;
  ImGuiStyle& style = ImGui::GetStyle();

  // Node colors - match editor panel backgrounds
  ImNodes::PushColorStyle(ImNodesCol_NodeBackground, IM_COL32(20, 20, 20, 230));
  ImNodes::PushColorStyle(ImNodesCol_NodeBackgroundHovered,
                          IM_COL32(28, 28, 28, 230));
  ImNodes::PushColorStyle(ImNodesCol_NodeBackgroundSelected,
                          IM_COL32(28, 28, 28, 230));
  ImNodes::PushColorStyle(ImNodesCol_NodeOutline, IM_COL32(55, 55, 55, 200));

  // Title bar - use accent color
  ImU32 accent =
      ImGui::ColorConvertFloat4ToU32(imgui_colors[ImGuiCol_CheckMark]);
  ImU32 accent_dim =
      IM_COL32((accent & 0xFF) * 3 / 4, ((accent >> 8) & 0xFF) * 3 / 4,
               ((accent >> 16) & 0xFF) * 3 / 4, 200);
  ImNodes::PushColorStyle(ImNodesCol_TitleBar, accent_dim);
  ImNodes::PushColorStyle(ImNodesCol_TitleBarHovered, accent);
  ImNodes::PushColorStyle(ImNodesCol_TitleBarSelected, accent);

  // Links
  ImNodes::PushColorStyle(ImNodesCol_Link, IM_COL32(160, 160, 160, 200));
  ImNodes::PushColorStyle(ImNodesCol_LinkHovered, accent);
  ImNodes::PushColorStyle(ImNodesCol_LinkSelected, accent);

  // Pins
  ImNodes::PushColorStyle(ImNodesCol_Pin, IM_COL32(180, 180, 180, 255));
  ImNodes::PushColorStyle(ImNodesCol_PinHovered, accent);

  // Grid
  ImNodes::PushColorStyle(ImNodesCol_GridBackground, IM_COL32(14, 14, 14, 255));
  ImNodes::PushColorStyle(ImNodesCol_GridLine, IM_COL32(30, 30, 30, 255));
  ImNodes::PushColorStyle(ImNodesCol_GridLinePrimary,
                          IM_COL32(40, 40, 40, 255));

  // Style vars - match editor rounding
  ImNodes::PushStyleVar(ImNodesStyleVar_NodeCornerRounding,
                        style.FrameRounding);
  ImNodes::PushStyleVar(ImNodesStyleVar_NodePadding, ImVec2(10.0f, 6.0f));
  ImNodes::PushStyleVar(ImNodesStyleVar_NodeBorderThickness, 1.5f);
  ImNodes::PushStyleVar(ImNodesStyleVar_LinkThickness, 2.5f);
  ImNodes::PushStyleVar(ImNodesStyleVar_PinCircleRadius, 4.5f);

  SyncNodes(delegate);

  ImNodes::BeginNodeEditor();

  if (const char* hint = delegate.GetHint()) {
    const ImVec2 min = ImGui::GetWindowPos();
    const ImVec2 size = ImGui::GetWindowSize();
    ImGui::GetWindowDrawList()->AddText(
        ui::draw::GetCenteredTextPos(
            min, ImVec2(min.x + size.x, min.y + size.y), hint),
        ImGui::GetColorU32(ImGuiCol_TextDisabled), hint);
  }

  // Render nodes
  for (int i = 0; i < delegate.GetNodeCount(); i++) {
    int node_id = delegate.GetNodeId(i);

    unsigned int outline = delegate.GetNodeOutline(node_id);
    if (outline != 0) {
      ImNodes::PushColorStyle(ImNodesCol_NodeOutline, outline);
      ImNodes::PushStyleVar(ImNodesStyleVar_NodeBorderThickness, 3.0f);
    }
    unsigned int title = delegate.GetNodeTitleColor(node_id);
    if (title != 0) {
      ImNodes::PushColorStyle(ImNodesCol_TitleBar, title);
      ImNodes::PushColorStyle(ImNodesCol_TitleBarHovered, title);
      ImNodes::PushColorStyle(ImNodesCol_TitleBarSelected, title);
    }
    ImNodes::BeginNode(node_id);

    // Title bar
    ImNodes::BeginNodeTitleBar();
    ImGui::TextUnformatted(delegate.GetNodeTitle(node_id));
    ImNodes::EndNodeTitleBar();

    // Input pin
    if (delegate.HasInputPin(node_id)) {
      ImNodes::BeginInputAttribute(node_id * 2);
      ImGui::TextUnformatted("In");
      ImNodes::EndInputAttribute();
    }

    // Custom body content
    delegate.RenderNodeBody(node_id);

    // Output pin
    ImNodes::BeginOutputAttribute(node_id * 2 + 1);
    ImGui::TextUnformatted("Out");
    ImNodes::EndOutputAttribute();

    ImNodes::EndNode();
    if (title != 0) {
      ImNodes::PopColorStyle();
      ImNodes::PopColorStyle();
      ImNodes::PopColorStyle();
    }
    if (outline != 0) {
      ImNodes::PopStyleVar();
      ImNodes::PopColorStyle();
    }
  }

  // Render links
  for (int i = 0; i < delegate.GetLinkCount(); i++) {
    int link_id = delegate.GetLinkId(i);
    int from_pin = delegate.GetLinkFromPin(link_id);
    int to_pin = delegate.GetLinkToPin(link_id);
    if (from_pin < 0 || to_pin < 0) {
      continue;
    }
    unsigned int color = delegate.GetLinkColor(link_id);
    if (color != 0) {
      ImNodes::PushColorStyle(ImNodesCol_Link, color);
    }
    ImNodes::Link(link_id, from_pin, to_pin);
    if (color != 0) {
      ImNodes::PopColorStyle();
    }
    drawn_links_.insert(link_id);
  }

  // Capture "editor hovered" while we're still inside the imnodes scrolling
  // child. After EndNodeEditor the current ImGui window is the outer parent
  // and IsWindowHovered() returns false because the (now-ended) child still
  // blocks the hover test, so we must sample it here.
  const bool editor_hovered_this_frame = ImNodes::IsEditorHovered();

  ImNodes::EndNodeEditor();
  const bool focused =
      ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows) &&
      !ImGui::GetIO().WantTextInput;

  if (link_to_select_ >= 0 && drawn_links_.contains(link_to_select_)) {
    ImNodes::ClearNodeSelection();
    ImNodes::ClearLinkSelection();
    ImNodes::SelectLink(link_to_select_);
    link_to_select_ = -1;
  }
  if (seeded_nodes_.contains(node_to_select_)) {
    ImNodes::ClearNodeSelection();
    ImNodes::ClearLinkSelection();
    ImNodes::SelectNode(node_to_select_);
    node_to_select_ = -1;
  }

  // Detect right-click targets. IsNodeHovered / IsLinkHovered must be called
  // after EndNodeEditor per the imnodes API.
  if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
    int hovered_node = -1;
    int hovered_link = -1;

    if (ImNodes::IsNodeHovered(&hovered_node)) {
      right_clicked_node_ = hovered_node;
      right_clicked_link_ = -1;
      ImGui::OpenPopup("##NodeContextMenu");
    } else if (ImNodes::IsLinkHovered(&hovered_link)) {
      right_clicked_link_ = hovered_link;
      right_clicked_node_ = -1;
      ImGui::OpenPopup("##LinkContextMenu");
    } else if (editor_hovered_this_frame) {
      right_clicked_node_ = -1;
      right_clicked_link_ = -1;
      ImVec2 mouse = ImGui::GetMousePos();
      context_menu_pos_ = glm::vec2(mouse.x, mouse.y);
      ImGui::OpenPopup("##GraphContextMenu");
    }
  }

  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(8, 8));

  if (ImGui::BeginPopup("##GraphContextMenu")) {
    int type_count = delegate.GetAddableNodeTypeCount();
    for (int i = 0; i < type_count; i++) {
      const char* type_name = delegate.GetAddableNodeType(i);
      if (ImGui::MenuItem(type_name)) {
        delegate.OnAddNode(type_name, context_menu_pos_);
        // The delegate just added a node, but the main seed loop at the top
        // of Render already ran this frame. Any id the delegate now reports
        // that we haven't seeded is the just-added one - place it at the
        // click (screen space) so it lands under the cursor, then mark it
        // seeded so the readback loop persists the editor-space coords.
        for (int j = 0; j < delegate.GetNodeCount(); j++) {
          int new_id = delegate.GetNodeId(j);
          if (seeded_nodes_.insert(new_id).second) {
            ImNodes::SetNodeScreenSpacePos(
                new_id, ImVec2(context_menu_pos_.x, context_menu_pos_.y));
            node_to_select_ = new_id;
          }
        }
      }
    }
    ImGui::EndPopup();
  }

  if (ImGui::BeginPopup("##NodeContextMenu")) {
    if (right_clicked_node_ >= 0) {
      ImGui::TextDisabled("%s", delegate.GetNodeTitle(right_clicked_node_));
      ImGui::Separator();
      delegate.RenderNodeMenu(right_clicked_node_);
      if (delegate.CanDeleteNode(right_clicked_node_) &&
          ImGui::MenuItem("Remove State")) {
        delegate.OnNodeDeleted(right_clicked_node_);
        right_clicked_node_ = -1;
      }
    }
    ImGui::EndPopup();
  }

  if (ImGui::BeginPopup("##LinkContextMenu")) {
    if (right_clicked_link_ >= 0) {
      ImGui::TextDisabled("Transition");
      ImGui::Separator();
      if (ImGui::MenuItem("Remove Transition")) {
        delegate.OnLinkDeleted(right_clicked_link_);
        right_clicked_link_ = -1;
      }
    }
    ImGui::EndPopup();
  }

  ImGui::PopStyleVar();

  // Pop style
  ImNodes::PopStyleVar(5);
  ImNodes::PopColorStyle();  // PinHovered
  ImNodes::PopColorStyle();  // Pin
  ImNodes::PopColorStyle();  // LinkSelected
  ImNodes::PopColorStyle();  // LinkHovered
  ImNodes::PopColorStyle();  // Link
  ImNodes::PopColorStyle();  // TitleBarSelected
  ImNodes::PopColorStyle();  // TitleBarHovered
  ImNodes::PopColorStyle();  // TitleBar
  ImNodes::PopColorStyle();  // NodeOutline
  ImNodes::PopColorStyle();  // NodeBackgroundSelected
  ImNodes::PopColorStyle();  // NodeBackgroundHovered
  ImNodes::PopColorStyle();  // NodeBackground
  ImNodes::PopColorStyle();  // GridLinePrimary
  ImNodes::PopColorStyle();  // GridLine
  ImNodes::PopColorStyle();  // GridBackground

  // Read back node positions. Skip nodes added during this frame (e.g. via
  // the context menu's OnAddNode callback, which fires *after* the seed loop
  // above) - imnodes doesn't know about them yet and querying the position
  // would assert.
  for (int i = 0; i < delegate.GetNodeCount(); i++) {
    int node_id = delegate.GetNodeId(i);
    if (seeded_nodes_.count(node_id) == 0) {
      continue;
    }
    // Grid space, so that scrolling does not move the nodes.
    ImVec2 pos = ImNodes::GetNodeGridSpacePos(node_id);
    delegate.SetNodePosition(node_id, {pos.x, pos.y});
  }

  // Handle new link creation
  int from_pin, to_pin;
  if (ImNodes::IsLinkCreated(&from_pin, &to_pin)) {
    // Output pins are odd (node_id * 2 + 1), input pins are even (node_id * 2)
    int from_node = from_pin / 2;
    int to_node = to_pin / 2;
    if (from_node != to_node) {
      delegate.OnLinkCreated(from_node, to_node);
      for (int i = 0; i < delegate.GetLinkCount(); i++) {
        if (!drawn_links_.contains(delegate.GetLinkId(i))) {
          link_to_select_ = delegate.GetLinkId(i);
        }
      }
    }
  }

  // Handle link deletion
  int destroyed_link;
  if (ImNodes::IsLinkDestroyed(&destroyed_link)) {
    delegate.OnLinkDeleted(destroyed_link);
  }

  // Handle selection
  int num_selected_nodes = ImNodes::NumSelectedNodes();
  int num_selected_links = ImNodes::NumSelectedLinks();

  if (num_selected_nodes == 1) {
    int selected;
    ImNodes::GetSelectedNodes(&selected);
    delegate.OnNodeSelected(selected);
  } else if (num_selected_links == 1) {
    int selected;
    ImNodes::GetSelectedLinks(&selected);
    delegate.OnLinkSelected(selected);
  } else if (num_selected_nodes == 0 && num_selected_links == 0) {
    delegate.OnSelectionCleared();
  }

  // Handle delete key
  if (focused && ImGui::IsKeyPressed(ImGuiKey_Delete)) {
    if (num_selected_links > 0) {
      std::vector<int> selected(num_selected_links);
      ImNodes::GetSelectedLinks(selected.data());
      for (int link_id : selected) {
        delegate.OnLinkDeleted(link_id);
      }
      ImNodes::ClearLinkSelection();
    }
    if (num_selected_nodes > 0) {
      std::vector<int> selected(num_selected_nodes);
      ImNodes::GetSelectedNodes(selected.data());
      for (int node_id : selected) {
        if (delegate.CanDeleteNode(node_id)) {
          delegate.OnNodeDeleted(node_id);
        }
      }
      ImNodes::ClearNodeSelection();
    }
  }
}

}  // namespace wiesel::editor
