
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "systems/w_canvas_system.h"
#include <algorithm>
#include "scene/w_entity.h"
#include "ui/w_ui_document.h"

namespace wiesel {

entt::entity CanvasSystem::FindCanvas(const entt::registry& registry,
                                      entt::entity entity) {
  while (entity != entt::null && !registry.any_of<CanvasComponent>(entity)) {
    const auto* tree = registry.try_get<TreeComponent>(entity);
    entity = tree ? tree->parent : entt::null;
  }
  return entity;
}

CanvasPlace CanvasSystem::PlaceIn(const entt::registry& registry,
                                  entt::entity canvas, const ViewArea& area) {
  CanvasPlace place{area};
  const auto* scaler = registry.try_get<CanvasScalerComponent>(canvas);
  if (scaler && scaler->scale_mode == ScaleMode::ScaleWithScreenSize) {
    const glm::vec2 scale = area.size / scaler->reference_resolution;
    place.scale = glm::mix(scale.x, scale.y, scaler->match_width_or_height);
  }
  return place;
}

std::optional<CanvasPlace> CanvasSystem::FindPlace(
    const entt::registry& registry, entt::entity canvas,
    const glm::vec2& screen_size) {
  const auto* component = registry.try_get<CanvasComponent>(canvas);
  if (!component || component->render_mode == CanvasRenderMode::WorldSpace) {
    return std::nullopt;
  }
  ViewArea area{{0.0f, 0.0f}, screen_size};
  if (component->render_mode == CanvasRenderMode::ScreenSpaceCamera) {
    const auto* camera =
        registry.valid(component->camera_entity)
            ? registry.try_get<CameraComponent>(component->camera_entity)
            : nullptr;
    if (!camera || !camera->enabled) {
      return std::nullopt;
    }
    area = camera->AreaIn(screen_size);
  }
  return PlaceIn(registry, canvas, area);
}

void CanvasSystem::Update(Scene& scene, glm::vec2 screen_size) {
  PROFILE_ZONE_SCOPED_N("CanvasSystem::Update");
  // Collect canvas roots and sort by sort_order so higher values draw on top
  std::vector<entt::entity> canvas_roots;
  for (const auto& handle : scene.GetAllEntitiesWith<CanvasComponent>()) {
    canvas_roots.push_back(handle);
  }
  std::sort(canvas_roots.begin(), canvas_roots.end(),
            [&scene](entt::entity a, entt::entity b) {
              return scene.GetComponent<CanvasComponent>(a).sort_order <
                     scene.GetComponent<CanvasComponent>(b).sort_order;
            });

  int32_t draw_order = 0;
  for (const auto& handle : canvas_roots) {
    Entity entity{handle, &scene};
    auto& canvas = entity.GetComponent<CanvasComponent>();

    // The size of the canvas in its own units
    glm::vec2 effective_size = screen_size;
    if (canvas.render_mode == CanvasRenderMode::WorldSpace) {
      // World-space canvases use their own RectTransform size as the layout area,
      // not the camera viewport. The scaler's reference_resolution defines the
      // canvas coordinate space.
      if (entity.HasComponent<CanvasScalerComponent>()) {
        auto& scaler = entity.GetComponent<CanvasScalerComponent>();
        if (scaler.scale_mode == ScaleMode::ScaleWithScreenSize) {
          effective_size = scaler.reference_resolution;
        }
      } else if (entity.HasComponent<RectangleTransformComponent>()) {
        auto& rt = entity.GetComponent<RectangleTransformComponent>();
        if (rt.size.x > 0 && rt.size.y > 0) {
          effective_size = rt.size;
        }
      }
    } else {
      // The editor shows it in the scene even while its camera is off.
      const entt::registry& registry = scene.GetRegistry();
      effective_size =
          FindPlace(registry, handle, screen_size)
              .value_or(PlaceIn(registry, handle, {{0.0f, 0.0f}, screen_size}))
              .Size();
    }

    // Canvas root rect
    glm::vec2 parent_pos = {0, 0};
    glm::vec2 parent_size = effective_size;

    // If the canvas root itself has a RectangleTransformComponent, apply it
    if (entity.HasComponent<RectangleTransformComponent>()) {
      auto& rt = entity.GetComponent<RectangleTransformComponent>();
      glm::vec2 anchor_origin = ComputeAnchorOrigin(rt.anchor, effective_size);
      glm::vec2 resolved_size;
      resolved_size.x = rt.size_mode_x == SizeMode::Percent
                            ? rt.size.x * effective_size.x
                            : rt.size.x;
      resolved_size.y = rt.size_mode_y == SizeMode::Percent
                            ? rt.size.y * effective_size.y
                            : rt.size.y;
      // Canvas root with zero size defaults to fill the effective screen
      if (resolved_size.x <= 0.0f) {
        resolved_size.x = effective_size.x;
      }
      if (resolved_size.y <= 0.0f) {
        resolved_size.y = effective_size.y;
      }
      rt.computed_size = resolved_size * rt.scale;
      glm::vec2 pivot_offset = ComputeAnchorOrigin(rt.pivot, rt.computed_size);
      rt.computed_position = anchor_origin - pivot_offset + rt.position;
      rt.draw_order = draw_order++;
      parent_pos = rt.computed_position;
      parent_size = rt.computed_size;
    }

    LayoutChildren(scene, handle, parent_pos, parent_size, &canvas, draw_order);
  }
}

glm::vec2 CanvasSystem::ComputeAnchorOrigin(AnchorPreset anchor,
                                            glm::vec2 parent_size) {
  switch (anchor) {
    case AnchorPreset::TopLeft:
      return {0, 0};
    case AnchorPreset::TopCenter:
      return {parent_size.x * 0.5f, 0};
    case AnchorPreset::TopRight:
      return {parent_size.x, 0};
    case AnchorPreset::MiddleLeft:
      return {0, parent_size.y * 0.5f};
    case AnchorPreset::MiddleCenter:
      return {parent_size.x * 0.5f, parent_size.y * 0.5f};
    case AnchorPreset::MiddleRight:
      return {parent_size.x, parent_size.y * 0.5f};
    case AnchorPreset::BottomLeft:
      return {0, parent_size.y};
    case AnchorPreset::BottomCenter:
      return {parent_size.x * 0.5f, parent_size.y};
    case AnchorPreset::BottomRight:
      return {parent_size.x, parent_size.y};
    case AnchorPreset::StretchAll:
      return {0, 0};
    default:
      return {0, 0};
  }
}

void CanvasSystem::LayoutChildren(Scene& scene, entt::entity parent,
                                  glm::vec2 parent_pos, glm::vec2 parent_size,
                                  const CanvasComponent* canvas,
                                  int32_t& draw_order) {
  if (!scene.HasComponent<TreeComponent>(parent)) {
    return;
  }
  auto& tree = scene.GetComponent<TreeComponent>(parent);

  // Apply parent padding to get content area
  glm::vec2 content_pos = parent_pos;
  glm::vec2 content_size = parent_size;
  if (scene.HasComponent<RectangleTransformComponent>(parent)) {
    auto& parent_rt = scene.GetComponent<RectangleTransformComponent>(parent);
    content_pos.x += parent_rt.padding.x;                         // left
    content_pos.y += parent_rt.padding.y;                         // top
    content_size.x -= parent_rt.padding.x + parent_rt.padding.z;  // left+right
    content_size.y -= parent_rt.padding.y + parent_rt.padding.w;  // top+bottom
  }

  // Initialize cursor with start spacing
  float cursor = (canvas ? canvas->start_spacing : 0.0f);

  for (entt::entity child : tree.children) {
    if (!scene.HasComponent<RectangleTransformComponent>(child)) {
      continue;
    }
    auto& rt = scene.GetComponent<RectangleTransformComponent>(child);

    // Resolve size - auto-size from text only when size is zero (auto)
    glm::vec2 resolved_size;
    resolved_size.x = rt.size_mode_x == SizeMode::Percent
                          ? rt.size.x * content_size.x
                          : rt.size.x;
    resolved_size.y = rt.size_mode_y == SizeMode::Percent
                          ? rt.size.y * content_size.y
                          : rt.size.y;

    // UIDocument with zero size fills parent
    if (scene.HasComponent<UIDocumentComponent>(child) &&
        resolved_size.x <= 0.0f && resolved_size.y <= 0.0f) {
      resolved_size = content_size;
    }
    rt.computed_size = resolved_size * rt.scale;

    if (!canvas || canvas->direction == LayoutDirection::None) {
      // Free positioning: anchor on parent - pivot on self + offset
      glm::vec2 anchor_origin = ComputeAnchorOrigin(rt.anchor, content_size);
      glm::vec2 pivot_offset = ComputeAnchorOrigin(rt.pivot, rt.computed_size);
      rt.computed_position = content_pos + anchor_origin - pivot_offset +
                             rt.position + glm::vec2(rt.margin.x, rt.margin.y);
    } else if (canvas->direction == LayoutDirection::Row) {
      cursor += rt.margin.x;  // left margin
      rt.computed_position.x = content_pos.x + cursor;
      switch (canvas->alignment) {
        case ChildAlignment::Start:
          rt.computed_position.y = content_pos.y + rt.margin.y;
          break;
        case ChildAlignment::Center:
          rt.computed_position.y =
              content_pos.y + (content_size.y - rt.computed_size.y) * 0.5f;
          break;
        case ChildAlignment::End:
          rt.computed_position.y =
              content_pos.y + content_size.y - rt.computed_size.y - rt.margin.w;
          break;
      }
      cursor += rt.computed_size.x + rt.margin.z + canvas->spacing;
    } else if (canvas->direction == LayoutDirection::Column) {
      cursor += rt.margin.y;  // top margin
      rt.computed_position.y = content_pos.y + cursor;
      switch (canvas->alignment) {
        case ChildAlignment::Start:
          rt.computed_position.x = content_pos.x + rt.margin.x;
          break;
        case ChildAlignment::Center:
          rt.computed_position.x =
              content_pos.x + (content_size.x - rt.computed_size.x) * 0.5f;
          break;
        case ChildAlignment::End:
          rt.computed_position.x =
              content_pos.x + content_size.x - rt.computed_size.x - rt.margin.z;
          break;
      }
      cursor += rt.computed_size.y + rt.margin.w + canvas->spacing;
    }

    rt.draw_order = draw_order++;

    glm::vec2 child_origin = rt.computed_position;

    // Recurse into children. If child has its own CanvasComponent,
    // use its layout settings; otherwise inherit parent's.
    const CanvasComponent* child_canvas = nullptr;
    if (scene.HasComponent<CanvasComponent>(child)) {
      child_canvas = &scene.GetComponent<CanvasComponent>(child);
    }
    LayoutChildren(scene, child, child_origin, rt.computed_size, child_canvas,
                   draw_order);
  }
}

void CanvasSystem::OnEvent(wiesel::Event& event) {}
}  // namespace wiesel
