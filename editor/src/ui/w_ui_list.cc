//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "ui/w_ui_list.h"

#include <imgui.h>

#include "ui/w_ui_draw.h"
#include "ui/w_ui_layout.h"
#include "ui/w_ui_row.h"
#include "ui/w_ui_style.h"
#include "util/imgui/imgui_lucide.h"

namespace wiesel::editor::ui::list {

namespace {

constexpr float kAccentWidth = 2.0f;

void DrawRow(const Row& entry, const ImVec2& min, const ImVec2& max,
             bool selected, bool hovered, float text_right) {
  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImGuiStyle& s = ImGui::GetStyle();
  row::DrawRowHighlight(dl, min, max, selected, hovered);
  if (entry.fill > 0.0f) {
    dl->AddRectFilled(
        min,
        ImVec2(min.x + (max.x - min.x) * std::min(entry.fill, 1.0f), max.y),
        ImGui::GetColorU32(ImGuiCol_CheckMark, 0.18f));
  }
  if (selected) {
    dl->AddRectFilled(min, ImVec2(min.x + kAccentWidth, max.y),
                      ImGui::GetColorU32(ImGuiCol_CheckMark));
  }

  const float cy = (min.y + max.y) * 0.5f;
  const float text_y = cy - ImGui::GetTextLineHeight() * 0.5f;
  const float note_x = text_right - ImGui::CalcTextSize(entry.note.c_str()).x;
  dl->AddText(ImVec2(note_x, text_y),
              entry.playing ? style::kPlayingColor
                            : ImGui::GetColorU32(ImGuiCol_TextDisabled),
              entry.note.c_str());

  float x = min.x + s.WindowPadding.x;
  dl->PushClipRect(min, ImVec2(note_x - s.ItemInnerSpacing.x, max.y), true);
  draw::IconLabelInline(dl, x, cy, entry.icon, entry.label.c_str(),
                        ImGui::GetColorU32(ImGuiCol_TextDisabled),
                        ImGui::GetColorU32(ImGuiCol_Text));
  dl->PopClipRect();
}

}  // namespace

Action Sortable(const char* id, const std::vector<Row>& rows, int selected,
                bool can_remove) {
  Action action;
  const layout::WindowEdges edges = layout::GetWindowEdges();
  const float height = ImGui::GetFrameHeight();
  const float remove_width = can_remove ? height : 0.0f;

  ImGui::PushID(id);
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,
                      ImVec2(ImGui::GetStyle().ItemSpacing.x, 0.0f));
  for (int i = 0; i < static_cast<int>(rows.size()); i++) {
    ImGui::PushID(i);
    const ImVec2 min(edges.left, ImGui::GetCursorScreenPos().y);
    const ImVec2 max(edges.right, min.y + height);

    const float width = ImGui::GetContentRegionAvail().x - remove_width;
    const float text_right = ImGui::GetCursorScreenPos().x + width;
    if (ImGui::InvisibleButton("##row", ImVec2(width, height))) {
      action.clicked = i;
    }
    bool hovered = ImGui::IsItemHovered();
    // The id keeps rows from being dropped in another list.
    if (ImGui::BeginDragDropSource()) {
      ImGui::SetDragDropPayload(id, &i, sizeof(i));
      ImGui::TextUnformatted(rows[i].label.c_str());
      ImGui::EndDragDropSource();
    }
    if (ImGui::BeginDragDropTarget()) {
      const ImGuiPayload* dropped = ImGui::AcceptDragDropPayload(
          id, ImGuiDragDropFlags_AcceptBeforeDelivery |
                  ImGuiDragDropFlags_AcceptNoDrawDefaultRect);
      if (dropped) {
        const int from = *static_cast<const int*>(dropped->Data);
        const float y = from < i ? max.y : min.y;
        ImGui::GetForegroundDrawList()->AddLine(
            ImVec2(min.x, y), ImVec2(max.x, y),
            ImGui::GetColorU32(ImGuiCol_CheckMark), 2.0f);
        if (dropped->IsDelivery() && from != i) {
          action.from = from;
          action.to = i;
        }
      }
      ImGui::EndDragDropTarget();
    }

    bool remove_hovered = false;
    if (can_remove) {
      ImGui::SameLine(0.0f, 0.0f);
      if (ImGui::InvisibleButton("##remove", ImVec2(height, height))) {
        action.removed = i;
      }
      remove_hovered = ImGui::IsItemHovered();
      hovered |= remove_hovered;
    }

    DrawRow(rows[i], min, max, i == selected, hovered, text_right);
    if (hovered && can_remove) {
      const ImVec2 at = draw::GetCenteredTextPos(
          ImGui::GetItemRectMin(), ImGui::GetItemRectMax(), ICON_LC_X);
      ImGui::GetWindowDrawList()->AddText(
          at,
          ImGui::GetColorU32(remove_hovered ? ImGuiCol_Text
                                            : ImGuiCol_TextDisabled),
          ICON_LC_X);
    }
    ImGui::PopID();
  }
  ImGui::PopStyleVar();
  ImGui::PopID();
  return action;
}

}  // namespace wiesel::editor::ui::list
