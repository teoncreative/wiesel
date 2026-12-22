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

#include <imgui.h>

#include "particles/w_particle_curve.h"

// ImGui widgets for the particle value types. Each returns true on the frame
// it changed its target.

namespace wiesel::editor {

// Read-only miniature of a curve, drawn in the given rectangle.
void DrawCurvePreview(ImDrawList* draw_list, const ImVec2& min,
                      const ImVec2& max, const ParticleCurve& curve,
                      ImU32 color);

// Read-only strip of a gradient over a checkerboard, so alpha shows.
void DrawGradientPreview(ImDrawList* draw_list, const ImVec2& min,
                         const ImVec2& max, const ParticleGradient& gradient);

// Full curve editor. Drag keys, double-click to add one, right-click or
// Delete to remove. `ghost` is drawn dimmed behind the curve for reference.
bool CurveEditor(const char* id, ParticleCurve& curve, const ImVec2& size,
                 const ParticleCurve* ghost = nullptr);

// Full gradient editor. Click under the bar to add a key, drag to move,
// right-click or Delete to remove.
bool GradientEditor(const char* id, ParticleGradient& gradient, float width);

struct ParticleValueOptions {
  float speed = 0.05f;
  float min = 0.0f;
  float max = 0.0f;  // min == max means unbounded
  const char* format = "%.3f";
  // What the curve's time axis means, for the tooltip.
  const char* time_axis = "particle lifetime";
};

// One labelled row for a ParticleValue: mode switch, the constants or curve
// thumbnails for the current mode, and an inline curve editor when expanded.
bool ParticleValueField(const char* label, ParticleValue& value,
                        const ParticleValueOptions& options = {});

// Same for a ParticleColor.
bool ParticleColorField(const char* label, ParticleColor& color,
                        const char* time_axis = "particle lifetime");

}  // namespace wiesel::editor
