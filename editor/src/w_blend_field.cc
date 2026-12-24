//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "w_blend_field.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <numeric>

#include "ui/w_ui_style.h"

namespace wiesel::editor {

namespace {

constexpr float kLineHeight = 96.0f;
constexpr float kPlaneHeight = 260.0f;
constexpr float kPointRadius = 4.5f;
// Added to the radius of a point that plays alone.
constexpr float kWeightRadius = 10.0f;
constexpr float kGrabRadius = 10.0f;
constexpr float kMargin = 1.25f;
constexpr int kNothing = -1;
constexpr int kTestPosition = -2;

// The distance of the grid lines, a round number that gives a handful.
float GridStep(float half_size) {
  float step = std::pow(10.0f, std::floor(std::log10(half_size)));
  if (half_size / step < 2.0f) {
    return step * 0.5f;
  }
  return half_size / step < 5.0f ? step : step * 2.0f;
}

// Shows every point, the middle and what is played.
void FitView(const Motion& motion, BlendFieldState& state, float aspect) {
  glm::vec2 low(0.0f);
  glm::vec2 high(0.0f);
  for (const MotionPoint& point : motion.points) {
    low = glm::min(low, point.at);
    high = glm::max(high, point.at);
  }
  if (motion.kind == MotionKind::Directions) {
    // The same scale both ways, around the center.
    float reach = std::max({-low.x, high.x, -low.y, high.y, 0.5f}) * kMargin;
    state.center = glm::vec2(0.0f);
    state.half_size = {reach * std::max(aspect, 1.0f),
                       reach * std::max(1.0f / aspect, 1.0f)};
    return;
  }
  state.center = (low + high) * 0.5f;
  state.half_size = glm::max((high - low) * 0.5f * kMargin, glm::vec2(0.5f));
}

// Maps between parameters and the screen. Up is where y grows.
struct Mapping {
  ImVec2 min;
  ImVec2 size;
  glm::vec2 center;
  glm::vec2 half_size;

  ImVec2 ToScreen(const glm::vec2& at) const {
    glm::vec2 share = (at - center) / half_size * 0.5f;
    return {min.x + size.x * (0.5f + share.x),
            min.y + size.y * (0.5f - share.y)};
  }

  glm::vec2 FromScreen(const ImVec2& screen) const {
    glm::vec2 share = {(screen.x - min.x) / size.x - 0.5f,
                       0.5f - (screen.y - min.y) / size.y};
    return center + glm::clamp(share, -0.5f, 0.5f) * 2.0f * half_size;
  }
};

void DrawGrid(ImDrawList* dl, const Mapping& map, const Motion& motion) {
  const ImU32 line = ImGui::GetColorU32(ImGuiCol_Border, 0.5f);
  const ImU32 axis = ImGui::GetColorU32(ImGuiCol_Border);
  const ImU32 text = ImGui::GetColorU32(ImGuiCol_TextDisabled);
  const ImVec2 max(map.min.x + map.size.x, map.min.y + map.size.y);
  const float text_height = ImGui::GetTextLineHeight();
  const glm::vec2 low = map.center - map.half_size;
  const glm::vec2 high = map.center + map.half_size;

  const float step_x = GridStep(map.half_size.x);
  for (float x = std::ceil(low.x / step_x) * step_x; x <= high.x; x += step_x) {
    const bool is_axis = std::abs(x) < step_x * 0.01f;
    const float at = map.ToScreen({x, 0.0f}).x;
    dl->AddLine(ImVec2(at, map.min.y), ImVec2(at, max.y), is_axis ? axis : line,
                is_axis ? 1.5f : 1.0f);
    dl->AddText(ImVec2(at + 3.0f, max.y - text_height), text,
                std::format("{:g}", is_axis ? 0.0f : x).c_str());
  }
  if (motion.kind == MotionKind::Line) {
    return;
  }
  const float step_y = GridStep(map.half_size.y);
  for (float y = std::ceil(low.y / step_y) * step_y; y <= high.y; y += step_y) {
    const bool is_axis = std::abs(y) < step_y * 0.01f;
    const float at = map.ToScreen({0.0f, y}).y;
    dl->AddLine(ImVec2(map.min.x, at), ImVec2(max.x, at), is_axis ? axis : line,
                is_axis ? 1.5f : 1.0f);
    if (!is_axis) {
      dl->AddText(ImVec2(map.min.x + 3.0f, at), text,
                  std::format("{:g}", y).c_str());
    }
  }
  if (motion.kind == MotionKind::Directions) {
    // Points on one ring are as fast as each other.
    for (float r = step_x; r < glm::length(map.half_size); r += step_x) {
      dl->AddCircle(map.ToScreen({0.0f, 0.0f}),
                    r / map.half_size.x * map.size.x * 0.5f, line);
    }
  }
}

// The names below the points, as many as fit without covering each other. The
// selected one goes first.
void DrawNames(ImDrawList* dl, const Mapping& map,
               const std::vector<ImVec2>& points,
               std::span<const std::string> names, int selected) {
  std::vector<size_t> order(points.size());
  std::iota(order.begin(), order.end(), 0);
  if (selected >= 0 && selected < static_cast<int>(order.size())) {
    std::swap(order[0], order[selected]);
  }
  std::vector<ImRect> taken;
  for (size_t i : order) {
    const ImVec2 size = ImGui::CalcTextSize(names[i].c_str());
    const float right = map.min.x + map.size.x - size.x - 3.0f;
    const float left = map.min.x + 3.0f;
    const ImVec2 at(
        std::clamp(points[i].x - size.x * 0.5f, left, std::max(right, left)),
        points[i].y + 8.0f);
    const ImRect rect(at, ImVec2(at.x + size.x, at.y + size.y));
    if (std::ranges::any_of(taken, [&rect](const ImRect& other) {
          return other.Overlaps(rect);
        })) {
      continue;
    }
    taken.push_back(rect);
    dl->AddText(at,
                ImGui::GetColorU32(static_cast<int>(i) == selected
                                       ? ImGuiCol_Text
                                       : ImGuiCol_TextDisabled),
                names[i].c_str());
  }
}

float Distance(const ImVec2& a, const ImVec2& b) {
  return std::hypot(a.x - b.x, a.y - b.y);
}

// The nearest point under the mouse, or the test position.
int FindHeld(const Motion& motion, const Mapping& map, const ImVec2& mouse) {
  int held = kTestPosition;
  float nearest = kGrabRadius;
  for (size_t i = 0; i < motion.points.size(); i++) {
    glm::vec2 at = motion.points[i].at;
    if (motion.kind == MotionKind::Line) {
      at.y = 0.0f;
    }
    const float distance = Distance(map.ToScreen(at), mouse);
    if (distance < nearest) {
      nearest = distance;
      held = static_cast<int>(i);
    }
  }
  return held;
}

}  // namespace

bool BlendField(const char* id, Motion& motion, BlendFieldState& state,
                std::span<const std::string> names,
                std::span<const float> weights,
                const std::optional<glm::vec2>& live) {
  const bool is_line = motion.kind == MotionKind::Line;
  const ImVec2 size(ImGui::GetContentRegionAvail().x,
                    is_line ? kLineHeight : kPlaneHeight);
  if (size.x < 1.0f) {
    return false;
  }
  if (state.held == kNothing) {
    FitView(motion, state, size.x / size.y);
  }
  Mapping map = {ImGui::GetCursorScreenPos(), size, state.center,
                 state.half_size};
  if (is_line) {
    // What only exists in one direction sits in the middle of the other.
    map.center.y = 0.0f;
    map.half_size.y = 1.0f;
  }

  bool changed = false;
  ImGui::InvisibleButton(id, size);
  const ImVec2 mouse = ImGui::GetMousePos();
  const int hovered =
      ImGui::IsItemHovered() ? FindHeld(motion, map, mouse) : kNothing;
  if (ImGui::IsItemActivated()) {
    state.held = FindHeld(motion, map, mouse);
    if (state.held >= 0) {
      state.selected = state.held;
    }
  }
  if (!ImGui::IsItemActive()) {
    state.held = kNothing;
  } else {
    // Round numbers, a tenth of the grid.
    const glm::vec2 unit = {GridStep(map.half_size.x) * 0.1f,
                            GridStep(map.half_size.y) * 0.1f};
    glm::vec2 at = glm::round(map.FromScreen(mouse) / unit) * unit;
    if (is_line) {
      at.y = 0.0f;
    }
    if (state.held == kTestPosition) {
      state.test = at;
    } else if (state.held < static_cast<int>(motion.points.size()) &&
               ImGui::IsMouseDragging(ImGuiMouseButton_Left) &&
               motion.points[state.held].at != at) {
      motion.points[state.held].at = at;
      changed = true;
    }
  }

  ImDrawList* dl = ImGui::GetWindowDrawList();
  const ImVec2 max(map.min.x + size.x, map.min.y + size.y);
  const ImU32 accent = ImGui::GetColorU32(ImGuiCol_CheckMark);
  const ImU32 bright = ImGui::GetColorU32(ImGuiCol_Text);
  const ImU32 dim = ImGui::GetColorU32(ImGuiCol_TextDisabled);
  dl->AddRectFilled(map.min, max, ImGui::GetColorU32(ImGuiCol_FrameBg));
  dl->PushClipRect(map.min, max, true);
  DrawGrid(dl, map, motion);

  std::vector<ImVec2> points;
  for (size_t i = 0; i < motion.points.size(); i++) {
    glm::vec2 point = motion.points[i].at;
    if (is_line) {
      point.y = 0.0f;
    }
    const ImVec2 at = map.ToScreen(point);
    const bool selected = static_cast<int>(i) == state.selected;
    if (weights[i] > 0.0f) {
      dl->AddCircleFilled(at, kPointRadius + kWeightRadius * weights[i],
                          ImGui::GetColorU32(ImGuiCol_CheckMark, 0.35f));
    }
    dl->AddCircleFilled(at, kPointRadius, selected ? accent : dim);
    if (selected || static_cast<int>(i) == hovered) {
      dl->AddCircle(at, kPointRadius + 2.0f, bright, 0, 1.5f);
    }
    points.push_back(at);
  }
  DrawNames(dl, map, points, names, state.selected);

  if (live) {
    glm::vec2 clamped =
        glm::clamp(is_line ? glm::vec2(live->x, 0.0f) : *live,
                   map.center - map.half_size, map.center + map.half_size);
    dl->AddCircleFilled(map.ToScreen(clamped), 4.0f, ui::style::kPlayingColor);
    dl->AddCircle(map.ToScreen(clamped), 7.0f, ui::style::kPlayingColor);
  }

  const ImVec2 test = map.ToScreen(state.test);
  constexpr float kArm = 9.0f;
  dl->AddLine(ImVec2(test.x - kArm, test.y), ImVec2(test.x + kArm, test.y),
              bright, 1.5f);
  dl->AddLine(ImVec2(test.x, test.y - kArm), ImVec2(test.x, test.y + kArm),
              bright, 1.5f);
  dl->PopClipRect();
  dl->AddRect(map.min, max, ImGui::GetColorU32(ImGuiCol_Border));

  if (hovered >= 0 && state.held == kNothing) {
    const MotionPoint& point = motion.points[hovered];
    if (is_line) {
      ImGui::SetTooltip("%s at %g", names[hovered].c_str(), point.at.x);
    } else {
      ImGui::SetTooltip("%s at %g, %g", names[hovered].c_str(), point.at.x,
                        point.at.y);
    }
  }
  return changed;
}

}  // namespace wiesel::editor
