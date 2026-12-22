//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "w_particle_widgets.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#include "util/imgui/imgui_lucide.h"

namespace wiesel::editor {

namespace {

constexpr int kCurveSamples = 64;
constexpr int kGradientSegments = 32;
constexpr float kKeyRadius = 4.5f;
constexpr float kKeyGrabRadius = 9.0f;
constexpr float kCanvasPadding = 7.0f;
constexpr float kDefaultCurveHeight = 150.0f;
constexpr float kMarkerHeight = 11.0f;
constexpr float kMarkerHalfWidth = 5.0f;
constexpr float kMarkerGrabWidth = 8.0f;

// Label on the left half of the row, controls after it. Lines up with the
// rows other inspectors build through ui::field::PrefixLabel.
void BeginRow(const char* label) {
  const float width = ImGui::CalcItemWidth();
  const float x = ImGui::GetCursorPosX();
  ImGui::AlignTextToFramePadding();
  ImGui::TextUnformatted(label);
  ImGui::SameLine();
  ImGui::SetCursorPosX(x + width * 0.5f + ImGui::GetStyle().ItemInnerSpacing.x);
}

ImU32 ToColor(const glm::vec4& color) {
  return ImGui::ColorConvertFloat4ToU32(
      ImVec4(glm::clamp(color.r, 0.0f, 1.0f), glm::clamp(color.g, 0.0f, 1.0f),
             glm::clamp(color.b, 0.0f, 1.0f), glm::clamp(color.a, 0.0f, 1.0f)));
}

// Value range a curve is drawn in: 0..1, stretched to fit whatever the keys
// reach, and mirrored below zero once any key goes negative.
void CurveRange(const ParticleCurve& curve, float& io_min, float& io_max) {
  for (const ParticleCurveKey& key : curve.keys()) {
    io_min = std::min(io_min, key.value);
    io_max = std::max(io_max, key.value);
  }
}

void ApplyCurvePreset(int preset, std::vector<ParticleCurveKey>& keys,
                      ParticleCurveInterp& interp) {
  interp = ParticleCurveInterp::Smooth;
  switch (preset) {
    case 0:  // flat
      keys = {{0.0f, 1.0f}, {1.0f, 1.0f}};
      interp = ParticleCurveInterp::Linear;
      break;
    case 1:  // rise
      keys = {{0.0f, 0.0f}, {1.0f, 1.0f}};
      interp = ParticleCurveInterp::Linear;
      break;
    case 2:  // fall
      keys = {{0.0f, 1.0f}, {1.0f, 0.0f}};
      interp = ParticleCurveInterp::Linear;
      break;
    case 3:  // ease in
      keys = {{0.0f, 0.0f}, {0.6f, 0.15f}, {1.0f, 1.0f}};
      break;
    case 4:  // ease out
      keys = {{0.0f, 0.0f}, {0.4f, 0.85f}, {1.0f, 1.0f}};
      break;
    case 5:  // bell
      keys = {{0.0f, 0.0f}, {0.5f, 1.0f}, {1.0f, 0.0f}};
      break;
    case 6:  // fade in, hold, fade out
      keys = {{0.0f, 0.0f}, {0.15f, 1.0f}, {0.75f, 1.0f}, {1.0f, 0.0f}};
      interp = ParticleCurveInterp::Linear;
      break;
    default:
      break;
  }
}

// A color square that opens a picker. `width` is the full item width.
bool ColorSwatch(const char* id, glm::vec4& color, float width) {
  bool changed = false;
  ImGui::PushID(id);
  ImVec4 value(color.r, color.g, color.b, color.a);
  if (ImGui::ColorButton("##swatch", value,
                         ImGuiColorEditFlags_AlphaPreviewHalf,
                         ImVec2(width, ImGui::GetFrameHeight()))) {
    ImGui::OpenPopup("##picker");
  }
  if (ImGui::BeginPopup("##picker")) {
    if (ImGui::ColorPicker4("##color", &color.x,
                            ImGuiColorEditFlags_AlphaBar |
                                ImGuiColorEditFlags_AlphaPreviewHalf)) {
      changed = true;
    }
    ImGui::EndPopup();
  }
  ImGui::PopID();
  return changed;
}

// The small button at the end of a row that switches the value's mode.
// Returns the picked mode index, or -1.
int ModeMenu(const char* const* names, int count, int current) {
  int picked = -1;
  if (ImGui::Button(ICON_LC_CHEVRON_DOWN "##mode",
                    ImVec2(ImGui::GetFrameHeight(), 0.0f))) {
    ImGui::OpenPopup("##modes");
  }
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip("%s", names[current]);
  }
  if (ImGui::BeginPopup("##modes")) {
    for (int i = 0; i < count; i++) {
      if (ImGui::MenuItem(names[i], nullptr, i == current) && i != current) {
        picked = i;
      }
    }
    ImGui::EndPopup();
  }
  return picked;
}

// Which of a random pair the expanded editor works on. 0 is the upper one.
int PairSelector(ImGuiID id) {
  ImGuiStorage* storage = ImGui::GetStateStorage();
  int which = storage->GetInt(id, 0);
  if (ImGui::RadioButton("Max", which == 0)) {
    which = 0;
  }
  ImGui::SameLine();
  if (ImGui::RadioButton("Min", which == 1)) {
    which = 1;
  }
  storage->SetInt(id, which);
  return which;
}

}  // namespace

void DrawCurvePreview(ImDrawList* draw_list, const ImVec2& min,
                      const ImVec2& max, const ParticleCurve& curve,
                      ImU32 color) {
  float low = 0.0f;
  float high = 1.0f;
  CurveRange(curve, low, high);
  float span = std::max(high - low, 1e-4f);
  const float inset = 3.0f;
  float width = max.x - min.x - inset * 2.0f;
  float height = max.y - min.y - inset * 2.0f;
  if (width <= 1.0f || height <= 1.0f) {
    return;
  }
  ImVec2 points[kCurveSamples + 1];
  for (int i = 0; i <= kCurveSamples; i++) {
    float t = static_cast<float>(i) / kCurveSamples;
    float v = (curve.EvaluateExact(t) - low) / span;
    points[i] = ImVec2(min.x + inset + t * width,
                       max.y - inset - glm::clamp(v, 0.0f, 1.0f) * height);
  }
  draw_list->AddPolyline(points, kCurveSamples + 1, color, ImDrawFlags_None,
                         1.5f);
}

void DrawGradientPreview(ImDrawList* draw_list, const ImVec2& min,
                         const ImVec2& max, const ParticleGradient& gradient) {
  float width = max.x - min.x;
  float height = max.y - min.y;
  if (width <= 1.0f || height <= 1.0f) {
    return;
  }
  // Checkerboard, so transparent stretches read as transparent.
  const float cell = std::max(height * 0.5f, 3.0f);
  const ImU32 light = IM_COL32(150, 150, 150, 255);
  const ImU32 dark = IM_COL32(95, 95, 95, 255);
  draw_list->AddRectFilled(min, max, dark);
  int column = 0;
  for (float x = min.x; x < max.x; x += cell, column++) {
    for (int row = 0; row < 2; row++) {
      if ((column + row) % 2 != 0) {
        continue;
      }
      ImVec2 a(x, min.y + static_cast<float>(row) * cell);
      ImVec2 b(std::min(x + cell, max.x), std::min(a.y + cell, max.y));
      draw_list->AddRectFilled(a, b, light);
    }
  }
  for (int i = 0; i < kGradientSegments; i++) {
    float t0 = static_cast<float>(i) / kGradientSegments;
    float t1 = static_cast<float>(i + 1) / kGradientSegments;
    ImU32 left = ToColor(gradient.EvaluateExact(t0));
    ImU32 right = ToColor(gradient.EvaluateExact(t1));
    draw_list->AddRectFilledMultiColor(ImVec2(min.x + t0 * width, min.y),
                                       ImVec2(min.x + t1 * width, max.y), left,
                                       right, right, left);
  }
}

bool CurveEditor(const char* id, ParticleCurve& curve, const ImVec2& size_arg,
                 const ParticleCurve* ghost) {
  ImGui::PushID(id);
  const ImGuiStyle& style = ImGui::GetStyle();
  ImGuiStorage* storage = ImGui::GetStateStorage();
  bool changed = false;

  std::vector<ParticleCurveKey> keys = curve.keys();
  ParticleCurveInterp interp = curve.interp();

  float value_min = 0.0f;
  float value_max = 1.0f;
  CurveRange(curve, value_min, value_max);
  if (ghost) {
    CurveRange(*ghost, value_min, value_max);
  }
  if (value_min < 0.0f) {
    value_min = std::min(value_min, -1.0f);
  }
  float value_span = std::max(value_max - value_min, 1e-4f);

  ImVec2 size = size_arg;
  if (size.x <= 0.0f) {
    size.x = ImGui::GetContentRegionAvail().x;
  }
  if (size.y <= 0.0f) {
    size.y = kDefaultCurveHeight;
  }
  ImVec2 origin = ImGui::GetCursorScreenPos();
  ImGui::InvisibleButton(
      "##canvas", size,
      ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
  bool hovered = ImGui::IsItemHovered();

  ImVec2 plot_min(origin.x + kCanvasPadding, origin.y + kCanvasPadding);
  ImVec2 plot_max(origin.x + size.x - kCanvasPadding,
                  origin.y + size.y - kCanvasPadding);
  float plot_w = std::max(plot_max.x - plot_min.x, 1.0f);
  float plot_h = std::max(plot_max.y - plot_min.y, 1.0f);
  auto to_screen = [&](float time, float value) {
    return ImVec2(plot_min.x + time * plot_w,
                  plot_max.y - (value - value_min) / value_span * plot_h);
  };
  auto to_key = [&](const ImVec2& point) {
    ParticleCurveKey key;
    key.time = glm::clamp((point.x - plot_min.x) / plot_w, 0.0f, 1.0f);
    key.value =
        value_min +
        glm::clamp((plot_max.y - point.y) / plot_h, 0.0f, 1.0f) * value_span;
    return key;
  };

  ImDrawList* draw_list = ImGui::GetWindowDrawList();
  ImVec2 canvas_max(origin.x + size.x, origin.y + size.y);
  draw_list->AddRectFilled(origin, canvas_max,
                           ImGui::GetColorU32(ImGuiCol_FrameBg),
                           style.FrameRounding);
  const ImU32 grid_color = ImGui::GetColorU32(ImGuiCol_Border, 0.6f);
  for (int i = 0; i <= 4; i++) {
    float x = plot_min.x + plot_w * static_cast<float>(i) / 4.0f;
    draw_list->AddLine(ImVec2(x, plot_min.y), ImVec2(x, plot_max.y),
                       grid_color);
    float y = plot_min.y + plot_h * static_cast<float>(i) / 4.0f;
    draw_list->AddLine(ImVec2(plot_min.x, y), ImVec2(plot_max.x, y),
                       grid_color);
  }
  if (value_min < 0.0f) {
    float zero_y = to_screen(0.0f, 0.0f).y;
    draw_list->AddLine(ImVec2(plot_min.x, zero_y), ImVec2(plot_max.x, zero_y),
                       ImGui::GetColorU32(ImGuiCol_TextDisabled));
  }

  ImVec2 points[kCurveSamples + 1];
  if (ghost) {
    for (int i = 0; i <= kCurveSamples; i++) {
      float t = static_cast<float>(i) / kCurveSamples;
      points[i] = to_screen(t, ghost->EvaluateExact(t));
    }
    draw_list->AddPolyline(points, kCurveSamples + 1,
                           ImGui::GetColorU32(ImGuiCol_TextDisabled, 0.7f),
                           ImDrawFlags_None, 1.5f);
  }
  for (int i = 0; i <= kCurveSamples; i++) {
    float t = static_cast<float>(i) / kCurveSamples;
    points[i] = to_screen(t, curve.EvaluateExact(t));
  }
  draw_list->AddPolyline(points, kCurveSamples + 1,
                         ImGui::GetColorU32(ImGuiCol_PlotLines),
                         ImDrawFlags_None, 2.0f);

  ImGuiID selected_id = ImGui::GetID("##selected");
  ImGuiID dragging_id = ImGui::GetID("##dragging");
  int selected = storage->GetInt(selected_id, -1);
  bool dragging = storage->GetBool(dragging_id, false);
  int key_count = static_cast<int>(keys.size());
  if (selected >= key_count) {
    selected = -1;
  }

  const ImVec2 mouse = ImGui::GetIO().MousePos;
  int hovered_key = -1;
  if (hovered) {
    float best = kKeyGrabRadius * kKeyGrabRadius;
    for (int i = 0; i < key_count; i++) {
      ImVec2 p = to_screen(keys[i].time, keys[i].value);
      float dx = p.x - mouse.x;
      float dy = p.y - mouse.y;
      float distance = dx * dx + dy * dy;
      if (distance <= best) {
        best = distance;
        hovered_key = i;
      }
    }
  }

  if (hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) &&
      hovered_key < 0) {
    ParticleCurveKey added = to_key(mouse);
    int index = 0;
    while (index < key_count && keys[index].time <= added.time) {
      index++;
    }
    keys.insert(keys.begin() + index, added);
    key_count++;
    selected = index;
    dragging = true;
    changed = true;
  } else if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
    selected = hovered_key;
    dragging = hovered_key >= 0;
  }

  if (dragging) {
    if (ImGui::IsMouseDown(ImGuiMouseButton_Left) && selected >= 0) {
      // A key stays between its neighbors, so indices hold while dragging.
      ParticleCurveKey moved = to_key(mouse);
      float low = selected > 0 ? keys[selected - 1].time : 0.0f;
      float high = selected + 1 < key_count ? keys[selected + 1].time : 1.0f;
      moved.time = glm::clamp(moved.time, low, high);
      if (moved.time != keys[selected].time ||
          moved.value != keys[selected].value) {
        keys[selected] = moved;
        changed = true;
      }
    } else {
      dragging = false;
    }
  }

  bool remove = false;
  if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right) &&
      hovered_key >= 0) {
    selected = hovered_key;
    remove = true;
  }
  if (selected >= 0 && hovered && !ImGui::GetIO().WantTextInput &&
      ImGui::IsKeyPressed(ImGuiKey_Delete)) {
    remove = true;
  }
  if (remove && key_count > 1) {
    keys.erase(keys.begin() + selected);
    key_count--;
    selected = -1;
    dragging = false;
    changed = true;
  }

  for (int i = 0; i < key_count; i++) {
    ImVec2 p = to_screen(keys[i].time, keys[i].value);
    bool highlight = i == selected || i == hovered_key;
    draw_list->AddCircleFilled(
        p, kKeyRadius,
        ImGui::GetColorU32(highlight ? ImGuiCol_Text : ImGuiCol_PlotLines));
    draw_list->AddCircle(p, kKeyRadius, ImGui::GetColorU32(ImGuiCol_WindowBg));
  }
  // The range the canvas spans, since it stretches with the keys.
  char range_text[32];
  std::snprintf(range_text, sizeof(range_text), "%.2f", value_max);
  draw_list->AddText(ImVec2(plot_min.x + 2.0f, plot_min.y),
                     ImGui::GetColorU32(ImGuiCol_TextDisabled), range_text);
  std::snprintf(range_text, sizeof(range_text), "%.2f", value_min);
  draw_list->AddText(
      ImVec2(plot_min.x + 2.0f, plot_max.y - ImGui::GetFontSize()),
      ImGui::GetColorU32(ImGuiCol_TextDisabled), range_text);

  int interp_index = static_cast<int>(interp);
  ImGui::SetNextItemWidth(96.0f);
  if (ImGui::Combo("##interp", &interp_index, "Linear\0Smooth\0Step\0")) {
    interp = static_cast<ParticleCurveInterp>(interp_index);
    changed = true;
  }
  ImGui::SameLine();
  if (ImGui::Button("Presets")) {
    ImGui::OpenPopup("##presets");
  }
  if (ImGui::BeginPopup("##presets")) {
    const char* presets[] = {"Flat",     "Rise", "Fall",           "Ease In",
                             "Ease Out", "Bell", "Fade In and Out"};
    for (int i = 0; i < IM_ARRAYSIZE(presets); i++) {
      if (ImGui::MenuItem(presets[i])) {
        ApplyCurvePreset(i, keys, interp);
        key_count = static_cast<int>(keys.size());
        selected = -1;
        changed = true;
      }
    }
    ImGui::EndPopup();
  }
  ImGui::SameLine();
  if (selected >= 0) {
    float low = selected > 0 ? keys[selected - 1].time : 0.0f;
    float high = selected + 1 < key_count ? keys[selected + 1].time : 1.0f;
    ImGui::SetNextItemWidth(84.0f);
    if (ImGui::DragFloat("##time", &keys[selected].time, 0.005f, low, high,
                         "t %.3f", ImGuiSliderFlags_AlwaysClamp)) {
      changed = true;
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(84.0f);
    if (ImGui::DragFloat("##value", &keys[selected].value, 0.01f, 0.0f, 0.0f,
                         "v %.3f")) {
      changed = true;
    }
  } else {
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("Double-click adds a key, right-click removes one");
  }

  storage->SetInt(selected_id, selected);
  storage->SetBool(dragging_id, dragging);
  if (changed) {
    curve.Set(std::move(keys), interp);
  }
  ImGui::PopID();
  return changed;
}

bool GradientEditor(const char* id, ParticleGradient& gradient, float width) {
  ImGui::PushID(id);
  ImGuiStorage* storage = ImGui::GetStateStorage();
  bool changed = false;

  std::vector<ParticleGradientKey> keys = gradient.keys();
  int key_count = static_cast<int>(keys.size());

  if (width <= 0.0f) {
    width = ImGui::GetContentRegionAvail().x;
  }
  float bar_height = ImGui::GetFrameHeight();
  ImVec2 origin = ImGui::GetCursorScreenPos();
  ImVec2 size(width, bar_height + kMarkerHeight + 2.0f);
  ImGui::InvisibleButton(
      "##bar", size,
      ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
  bool hovered = ImGui::IsItemHovered();

  // Markers hang under the bar and may sit on its very ends, so the bar is
  // inset by half a marker.
  ImVec2 bar_min(origin.x + kMarkerHalfWidth, origin.y);
  ImVec2 bar_max(origin.x + width - kMarkerHalfWidth, origin.y + bar_height);
  float bar_width = std::max(bar_max.x - bar_min.x, 1.0f);
  ImDrawList* draw_list = ImGui::GetWindowDrawList();
  DrawGradientPreview(draw_list, bar_min, bar_max, gradient);
  draw_list->AddRect(bar_min, bar_max, ImGui::GetColorU32(ImGuiCol_Border));

  ImGuiID selected_id = ImGui::GetID("##selected");
  ImGuiID dragging_id = ImGui::GetID("##dragging");
  int selected = storage->GetInt(selected_id, -1);
  bool dragging = storage->GetBool(dragging_id, false);
  if (selected >= key_count) {
    selected = -1;
  }

  const ImVec2 mouse = ImGui::GetIO().MousePos;
  float mouse_time = glm::clamp((mouse.x - bar_min.x) / bar_width, 0.0f, 1.0f);
  int hovered_key = -1;
  if (hovered) {
    float best = kMarkerGrabWidth;
    for (int i = 0; i < key_count; i++) {
      float distance = std::abs(bar_min.x + keys[i].time * bar_width - mouse.x);
      if (distance <= best) {
        best = distance;
        hovered_key = i;
      }
    }
  }

  if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
    if (hovered_key >= 0) {
      selected = hovered_key;
    } else {
      ParticleGradientKey added;
      added.time = mouse_time;
      added.color = gradient.EvaluateExact(mouse_time);
      int index = 0;
      while (index < key_count && keys[index].time <= added.time) {
        index++;
      }
      keys.insert(keys.begin() + index, added);
      key_count++;
      selected = index;
      changed = true;
    }
    dragging = true;
  }
  if (dragging) {
    if (ImGui::IsMouseDown(ImGuiMouseButton_Left) && selected >= 0) {
      float low = selected > 0 ? keys[selected - 1].time : 0.0f;
      float high = selected + 1 < key_count ? keys[selected + 1].time : 1.0f;
      float time = glm::clamp(mouse_time, low, high);
      if (time != keys[selected].time) {
        keys[selected].time = time;
        changed = true;
      }
    } else {
      dragging = false;
    }
  }

  bool remove = false;
  if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right) &&
      hovered_key >= 0) {
    selected = hovered_key;
    remove = true;
  }
  if (selected >= 0 && hovered && !ImGui::GetIO().WantTextInput &&
      ImGui::IsKeyPressed(ImGuiKey_Delete)) {
    remove = true;
  }
  if (remove && key_count > 1) {
    keys.erase(keys.begin() + selected);
    key_count--;
    selected = -1;
    dragging = false;
    changed = true;
  }

  for (int i = 0; i < key_count; i++) {
    float x = bar_min.x + keys[i].time * bar_width;
    float top = bar_max.y + 1.0f;
    ImVec2 a(x, top);
    ImVec2 b(x - kMarkerHalfWidth, top + kMarkerHeight);
    ImVec2 c(x + kMarkerHalfWidth, top + kMarkerHeight);
    glm::vec4 opaque = keys[i].color;
    opaque.a = 1.0f;
    draw_list->AddTriangleFilled(a, b, c, ToColor(opaque));
    bool highlight = i == selected || i == hovered_key;
    draw_list->AddTriangle(
        a, b, c,
        ImGui::GetColorU32(highlight ? ImGuiCol_Text : ImGuiCol_TextDisabled),
        highlight ? 2.0f : 1.0f);
  }

  if (selected >= 0) {
    float low = selected > 0 ? keys[selected - 1].time : 0.0f;
    float high = selected + 1 < key_count ? keys[selected + 1].time : 1.0f;
    ImGui::SetNextItemWidth(84.0f);
    if (ImGui::DragFloat("##time", &keys[selected].time, 0.005f, low, high,
                         "t %.3f", ImGuiSliderFlags_AlwaysClamp)) {
      changed = true;
    }
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::ColorEdit4("##color", &keys[selected].color.x,
                          ImGuiColorEditFlags_AlphaBar |
                              ImGuiColorEditFlags_AlphaPreviewHalf)) {
      changed = true;
    }
  } else {
    ImGui::TextDisabled(
        "Click under the bar to add a key, right-click removes one");
  }

  storage->SetInt(selected_id, selected);
  storage->SetBool(dragging_id, dragging);
  if (changed) {
    gradient.Set(std::move(keys));
  }
  ImGui::PopID();
  return changed;
}

bool ParticleValueField(const char* label, ParticleValue& value,
                        const ParticleValueOptions& options) {
  ImGui::PushID(label);
  const ImGuiStyle& style = ImGui::GetStyle();
  ImGuiStorage* storage = ImGui::GetStateStorage();
  bool changed = false;

  BeginRow(label);
  float spacing = style.ItemInnerSpacing.x;
  float avail = std::max(
      ImGui::GetContentRegionAvail().x - ImGui::GetFrameHeight() - spacing,
      40.0f);

  ImGuiID expanded_id = ImGui::GetID("##expanded");
  bool expanded = storage->GetBool(expanded_id, false);
  bool uses_curve = value.mode == ParticleValueMode::Curve ||
                    value.mode == ParticleValueMode::CurveRange;

  switch (value.mode) {
    case ParticleValueMode::Constant: {
      ImGui::SetNextItemWidth(avail);
      changed |= ImGui::DragFloat("##constant", &value.constant, options.speed,
                                  options.min, options.max, options.format);
      break;
    }
    case ParticleValueMode::Range: {
      float half = (avail - spacing) * 0.5f;
      ImGui::SetNextItemWidth(half);
      changed |= ImGui::DragFloat("##min", &value.constant_min, options.speed,
                                  options.min, options.max, options.format);
      ImGui::SameLine(0.0f, spacing);
      ImGui::SetNextItemWidth(half);
      changed |= ImGui::DragFloat("##max", &value.constant, options.speed,
                                  options.min, options.max, options.format);
      break;
    }
    case ParticleValueMode::Curve:
    case ParticleValueMode::CurveRange: {
      float multiplier_width = std::min(avail * 0.45f, 90.0f);
      ImVec2 size(avail - multiplier_width - spacing, ImGui::GetFrameHeight());
      ImVec2 min = ImGui::GetCursorScreenPos();
      ImVec2 max(min.x + size.x, min.y + size.y);
      if (ImGui::InvisibleButton("##thumbnail", size)) {
        expanded = !expanded;
      }
      bool thumb_hovered = ImGui::IsItemHovered();
      ImDrawList* draw_list = ImGui::GetWindowDrawList();
      draw_list->AddRectFilled(
          min, max,
          ImGui::GetColorU32(thumb_hovered || expanded ? ImGuiCol_FrameBgHovered
                                                       : ImGuiCol_FrameBg),
          style.FrameRounding);
      if (value.mode == ParticleValueMode::CurveRange) {
        DrawCurvePreview(draw_list, min, max, value.curve_min,
                         ImGui::GetColorU32(ImGuiCol_TextDisabled));
      }
      DrawCurvePreview(draw_list, min, max, value.curve,
                       ImGui::GetColorU32(ImGuiCol_PlotLines));
      if (thumb_hovered) {
        ImGui::SetTooltip("Click to edit. Left to right is the %s.",
                          options.time_axis);
      }
      ImGui::SameLine(0.0f, spacing);
      ImGui::SetNextItemWidth(multiplier_width);
      changed |= ImGui::DragFloat("##multiplier", &value.multiplier,
                                  options.speed, 0.0f, 0.0f, "x %.3f");
      break;
    }
  }

  ImGui::SameLine(0.0f, spacing);
  const char* modes[] = {"Constant", "Random Between Two Constants", "Curve",
                         "Random Between Two Curves"};
  int picked =
      ModeMenu(modes, IM_ARRAYSIZE(modes), static_cast<int>(value.mode));
  if (picked >= 0) {
    ParticleValueMode mode = static_cast<ParticleValueMode>(picked);
    bool to_curve = mode == ParticleValueMode::Curve ||
                    mode == ParticleValueMode::CurveRange;
    // Entering a curve mode keeps the look: the old constant becomes the
    // multiplier of a curve that is flat until edited.
    if (to_curve && !uses_curve && value.constant != 0.0f) {
      value.multiplier = value.constant;
    }
    if (mode == ParticleValueMode::Range &&
        value.mode == ParticleValueMode::Constant) {
      value.constant_min = value.constant;
    }
    value.mode = mode;
    uses_curve = to_curve;
    expanded = to_curve;
    changed = true;
  }

  if (uses_curve && expanded) {
    ImGui::Indent();
    bool edit_min = false;
    if (value.mode == ParticleValueMode::CurveRange) {
      edit_min = PairSelector(ImGui::GetID("##pair")) == 1;
    }
    ParticleCurve& active = edit_min ? value.curve_min : value.curve;
    const ParticleCurve* ghost = nullptr;
    if (value.mode == ParticleValueMode::CurveRange) {
      ghost = edit_min ? &value.curve : &value.curve_min;
    }
    changed |= CurveEditor("##curve", active, ImVec2(0.0f, 0.0f), ghost);
    ImGui::Unindent();
  }

  storage->SetBool(expanded_id, expanded);
  ImGui::PopID();
  return changed;
}

bool ParticleColorField(const char* label, ParticleColor& color,
                        const char* time_axis) {
  ImGui::PushID(label);
  const ImGuiStyle& style = ImGui::GetStyle();
  ImGuiStorage* storage = ImGui::GetStateStorage();
  bool changed = false;

  BeginRow(label);
  float spacing = style.ItemInnerSpacing.x;
  float avail = std::max(
      ImGui::GetContentRegionAvail().x - ImGui::GetFrameHeight() - spacing,
      40.0f);

  ImGuiID expanded_id = ImGui::GetID("##expanded");
  bool expanded = storage->GetBool(expanded_id, false);
  bool uses_gradient = color.mode == ParticleColorMode::Gradient ||
                       color.mode == ParticleColorMode::GradientRange;

  switch (color.mode) {
    case ParticleColorMode::Constant: {
      changed |= ColorSwatch("##color", color.color, avail);
      break;
    }
    case ParticleColorMode::Range: {
      float half = (avail - spacing) * 0.5f;
      changed |= ColorSwatch("##min", color.color_min, half);
      ImGui::SameLine(0.0f, spacing);
      changed |= ColorSwatch("##max", color.color, half);
      break;
    }
    case ParticleColorMode::Gradient:
    case ParticleColorMode::GradientRange: {
      ImVec2 size(avail, ImGui::GetFrameHeight());
      ImVec2 min = ImGui::GetCursorScreenPos();
      ImVec2 max(min.x + size.x, min.y + size.y);
      if (ImGui::InvisibleButton("##thumbnail", size)) {
        expanded = !expanded;
      }
      bool thumb_hovered = ImGui::IsItemHovered();
      ImDrawList* draw_list = ImGui::GetWindowDrawList();
      if (color.mode == ParticleColorMode::GradientRange) {
        // Upper half is the max gradient, lower half the min.
        ImVec2 middle(max.x, min.y + size.y * 0.5f);
        DrawGradientPreview(draw_list, min, middle, color.gradient);
        DrawGradientPreview(draw_list, ImVec2(min.x, middle.y), max,
                            color.gradient_min);
      } else {
        DrawGradientPreview(draw_list, min, max, color.gradient);
      }
      draw_list->AddRect(
          min, max,
          ImGui::GetColorU32(thumb_hovered || expanded ? ImGuiCol_Text
                                                       : ImGuiCol_Border));
      if (thumb_hovered) {
        ImGui::SetTooltip("Click to edit. Left to right is the %s.", time_axis);
      }
      break;
    }
  }

  ImGui::SameLine(0.0f, spacing);
  const char* modes[] = {"Color", "Random Between Two Colors", "Gradient",
                         "Random Between Two Gradients"};
  int picked =
      ModeMenu(modes, IM_ARRAYSIZE(modes), static_cast<int>(color.mode));
  if (picked >= 0) {
    ParticleColorMode mode = static_cast<ParticleColorMode>(picked);
    if (mode == ParticleColorMode::Range &&
        color.mode == ParticleColorMode::Constant) {
      color.color_min = color.color;
    }
    color.mode = mode;
    uses_gradient = mode == ParticleColorMode::Gradient ||
                    mode == ParticleColorMode::GradientRange;
    expanded = uses_gradient;
    changed = true;
  }

  if (uses_gradient && expanded) {
    ImGui::Indent();
    bool edit_min = false;
    if (color.mode == ParticleColorMode::GradientRange) {
      edit_min = PairSelector(ImGui::GetID("##pair")) == 1;
    }
    changed |= GradientEditor(
        "##gradient", edit_min ? color.gradient_min : color.gradient, 0.0f);
    ImGui::Unindent();
  }

  storage->SetBool(expanded_id, expanded);
  ImGui::PopID();
  return changed;
}

}  // namespace wiesel::editor
