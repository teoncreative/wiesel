
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "w_editor_components.h"
#include "w_particle_widgets.h"

#include "w_editor.h"  // HierarchyDragPayload, for the constraint target drop
#include "ui/w_ui_field.h"
#include "ui/w_ui_section.h"
#include "util/imgui/imgui_lucide.h"

#include <backends/imgui_impl_vulkan.h>
#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>
#include <glm/gtc/type_ptr.hpp>
#include <typeindex>
#include "animation/w_animation.h"
#include "asset/w_asset_manager.h"
#include "asset/w_asset_registry.h"
#include "audio/w_audio.h"
#include "behavior/w_behavior.h"
#include "behavior/w_native_behavior.h"
#include "mono_wrappers.h"
#include "networking/w_replication_types.h"
#include "particles/w_line_renderer.h"
#include "scene/w_fog.h"
#include "particles/w_particle_component.h"
#include "physics/w_character_controller.h"
#include "physics/w_collider.h"
#include "physics/w_constraint.h"
#include "physics/w_mesh_collider_asset.h"
#include "physics/w_rigidbody.h"
#include "rendering/w_billboard_renderer.h"
#include "rendering/w_billboard_text.h"
#include "rendering/w_mesh.h"
#include "rendering/w_mesh_renderer.h"
#include "rendering/w_sprite.h"
#include "scene/w_lights.h"
#include "script/mono/w_monobehavior.h"
#include "script/w_script_field_registry.h"
#include "ui/w_canvas.h"
#include "ui/w_interactable.h"
#include "ui/w_navigable.h"
#include "ui/w_ui_document.h"
#include "util/w_dialogs.h"
#include "util/w_logger.h"
#include "w_application.h"
#include "w_engine.h"
#include "w_thumbnail_cache.h"

#include <ranges>

#include "asset/w_asset_utils.h"

namespace wiesel {

using editor::ui::field::PrefixLabel;
using editor::ui::field::RenderTexturePreview;

// Command stack pointer set by the editor each frame for undo/redo tracking.
static editor::CommandStack* s_command_stack = nullptr;

void SetInspectorCommandStack(editor::CommandStack* stack) {
  s_command_stack = stack;
}

static editor::ComponentEditRecorder s_edit_recorder;

// TOCHECK: the inspector has not been run with this. The recorder and the
// command it records are tested; that every widget's change shows up in the
// saved form within its own draw call is what the editor has to confirm.
void ObserveComponent(Entity entity, const ComponentType* type,
                      const std::function<void()>& draw) {
  if (!type || !s_command_stack) {
    draw();
    return;
  }
  s_edit_recorder.Observe(*s_command_stack, entity, *type, draw);
}

void CommitComponentEdits() {
  s_edit_recorder.Commit(!ImGui::IsAnyItemActive());
}

// Shared drag-drop handler: accepts AssetHandle or BrowserFile payloads,
// auto-imports if needed, returns a valid handle or null.
AssetHandle AcceptAssetDragDrop(AssetType required_type) {
  AssetHandle result;
  if (const ImGuiPayload* payload =
          ImGui::AcceptDragDropPayload("AssetHandle")) {
    AssetHandle dropped = *static_cast<const AssetHandle*>(payload->Data);
    const AssetMetadata* meta = Engine::asset_manager().GetMetadata(dropped);
    if (meta && meta->type == required_type) {
      result = dropped;
    }
  } else if (const ImGuiPayload* payload =
                 ImGui::AcceptDragDropPayload("BrowserFile")) {
    std::string file_path(static_cast<const char*>(payload->Data));
    std::string ext = std::filesystem::path(file_path).extension().string();
    if (ExtToAssetType(ext) == required_type) {
      auto physical_app = Engine::vfs()->GetPhysicalPath("app://");
      if (physical_app.has_value()) {
        auto rel = std::filesystem::relative(file_path, *physical_app);
        std::string vfs_path = "app://" + rel.generic_string();
        // Look up by VFS path - asset should already be imported by editor
        result = Engine::asset_manager().FindBySourcePath(vfs_path);
      }
    }
  }
  return result;
}

// Accepts an AssetHandle drag-drop payload, filtered by type.
// Returns true and writes the handle if accepted; false otherwise.
static bool AcceptAssetDragDrop(AssetType required_type,
                                AssetHandle& out_handle) {
  if (ImGui::BeginDragDropTarget()) {
    AssetHandle result = AcceptAssetDragDrop(required_type);
    ImGui::EndDragDropTarget();
    if (result.IsValid()) {
      out_handle = result;
      return true;
    }
  }
  return false;
}

// Renders an asset drag-drop field for a given type. Returns true if changed.
static bool AssetDropField(const char* label, AssetType type,
                           AssetHandle& handle) {
  std::string name = "(None)";
  const AssetMetadata* meta = nullptr;
  if (handle.IsValid()) {
    meta = Engine::asset_manager().GetMetadata(handle);
    if (meta) {
      name = meta->name;
    }
  }

  // Layout: label column (same width as PrefixLabel), then button fills rest
  float width = ImGui::CalcItemWidth();
  float label_end = ImGui::GetCursorPosX() + width * 0.5f +
                    ImGui::GetStyle().ItemInnerSpacing.x;

  // Show inline thumbnail next to the label
  ThumbnailCache* tc = ThumbnailCache::Get();
  if (tc && handle.IsValid() && meta) {
    ThumbnailEntry thumb = tc->GetOrCreate(handle, *meta);
    if (thumb.texture_id) {
      float h = ImGui::GetTextLineHeight();
      ImGui::Image(reinterpret_cast<ImTextureID>(thumb.texture_id),
                   ImVec2(h, h), thumb.uv0, thumb.uv1);
      ImGui::SameLine();
    }
  }

  ImGui::AlignTextToFramePadding();
  ImGui::Text("%s", label);
  ImGui::SameLine();
  ImGui::SetCursorPosX(label_end);
  std::string btn_id = name + "##assetdrop_" + label;
  ImGui::Button(btn_id.c_str(), ImVec2(-1, 0));

  // Hover tooltip with larger preview
  if (tc && handle.IsValid() && meta && ImGui::IsItemHovered()) {
    ThumbnailEntry thumb = tc->GetOrCreate(handle, *meta);
    if (thumb.texture_id) {
      ImGui::BeginTooltip();
      ImGui::Image(reinterpret_cast<ImTextureID>(thumb.texture_id),
                   thumb.FitSize(128), thumb.uv0, thumb.uv1);
      ImGui::TextDisabled("%u x %u", thumb.VisibleWidth(),
                          thumb.VisibleHeight());
      ImGui::EndTooltip();
    }
  }

  AssetHandle dropped;
  if (AcceptAssetDragDrop(type, dropped)) {
    handle = dropped;
    return true;
  }

  // Right-click to clear
  if (handle.IsValid() && ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
    handle = {};
    return true;
  }

  return false;
}

void RenderComponentImGui(TransformComponent& component, Entity entity) {
  if (editor::ui::section::ClosableTreeNode("Transform", nullptr)) {
    bool changed = false;
    changed |= ImGui::DragFloat3(
        PrefixLabel("Position").c_str(),
        reinterpret_cast<float*>(&component.PositionMut()), 0.1f);

    changed |= ImGui::DragFloat3(
        PrefixLabel("Rotation").c_str(),
        reinterpret_cast<float*>(&component.RotationMut()), 0.1f);

    changed |= ImGui::DragFloat3(
        PrefixLabel("Scale").c_str(),
        reinterpret_cast<float*>(&component.ScaleMut()), 0.1f);

    if (changed) {
      component.MarkChanged();
    }
    ImGui::TreePop();
  }
}

void RenderComponentImGui(LightDirectComponent& component, Entity entity) {
  bool visible = true;
  if (editor::ui::section::ClosableTreeNode("Directional Light", &visible)) {
    ImGui::DragFloat(PrefixLabel("Ambient").c_str(),
                     &component.light_data.base.ambient, 0.01f);

    ImGui::DragFloat(PrefixLabel("Diffuse").c_str(),
                     &component.light_data.base.diffuse, 0.1f);

    ImGui::DragFloat(PrefixLabel("Specular").c_str(),
                     &component.light_data.base.specular, 0.1f);

    ImGui::DragFloat(PrefixLabel("Density").c_str(),
                     &component.light_data.base.density, 0.1f);

    bool cast_shadows = component.light_data.cast_shadows != 0;
    if (ImGui::Checkbox(PrefixLabel("Cast Shadows").c_str(), &cast_shadows)) {
      component.light_data.cast_shadows = cast_shadows ? 1 : 0;
    }
    ImGui::SetItemTooltip(
        "Off makes this a fill light. With cascaded shadows the first "
        "directional light that casts shadows is the sun, and the only one "
        "that does.");

    ImGui::DragFloat(PrefixLabel("Shadow Softness").c_str(),
                     &component.light_data.shadow_softness, 0.05f, 0.0f, 8.0f);
    ImGui::SetItemTooltip(
        "Blur of the cascaded shadow edges, when this light is the sun.");

    ImGui::ColorPicker3(
        PrefixLabel("Color").c_str(),
        reinterpret_cast<float*>(&component.light_data.base.color));

    ImGui::TreePop();
  }
  if (!visible) {
    entity.RemoveComponent<LightDirectComponent>();
    visible = true;
  }
}

void RenderComponentImGui(LightPointComponent& component, Entity entity) {
  bool visible = true;
  if (editor::ui::section::ClosableTreeNode("Point Light", &visible)) {
    ImGui::DragFloat(PrefixLabel("Ambient").c_str(),
                     &component.light_data.base.ambient, 0.01f);

    ImGui::DragFloat(PrefixLabel("Diffuse").c_str(),
                     &component.light_data.base.diffuse, 0.1f);

    ImGui::DragFloat(PrefixLabel("Specular").c_str(),
                     &component.light_data.base.specular, 0.1f);

    ImGui::DragFloat(PrefixLabel("Density").c_str(),
                     &component.light_data.base.density, 0.1f);

    if (ImGui::TreeNode("Attenuation")) {
      ImGui::DragFloat(PrefixLabel("Constant").c_str(),
                       &component.light_data.constant, 0.1f);

      ImGui::DragFloat(PrefixLabel("Linear").c_str(),
                       &component.light_data.linear, 0.1f);

      ImGui::DragFloat(PrefixLabel("Exp").c_str(), &component.light_data.exp,
                       0.1f);

      ImGui::DragFloat(PrefixLabel("Range").c_str(),
                       &component.light_data.range, 0.1f, 0.0f, 10000.0f);
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("How far it shines. 0 = until it is too faint.");
      }

      ImGui::TreePop();
    }
    bool cast_shadows = component.light_data.cast_shadows != 0;
    if (ImGui::Checkbox(PrefixLabel("Cast Shadows").c_str(), &cast_shadows)) {
      component.light_data.cast_shadows = cast_shadows ? 1 : 0;
    }
    ImGui::ColorPicker3(
        "Color", reinterpret_cast<float*>(&component.light_data.base.color));

    ImGui::TreePop();
  }
  if (!visible) {
    entity.RemoveComponent<LightPointComponent>();
    visible = true;
  }
}

void RenderComponentImGui(CameraComponent& component, Entity entity) {
  bool visible = true;
  if (editor::ui::section::ClosableTreeNode("Camera", &visible)) {
    bool changed = false;

    const char* proj_modes[] = {"Perspective", "Orthographic"};
    int proj_idx = static_cast<int>(component.projection_mode);
    if (ImGui::Combo(PrefixLabel("Projection").c_str(), &proj_idx, proj_modes,
                     2)) {
      component.projection_mode = static_cast<ProjectionMode>(proj_idx);
      changed = true;
    }

    if (component.projection_mode == ProjectionMode::Perspective) {
      changed |= ImGui::DragFloat(PrefixLabel("FOV").c_str(),
                                  &component.field_of_view, 1.0f, 1.0f, 179.0f);
    } else {
      changed |= ImGui::DragFloat(PrefixLabel("Size").c_str(),
                                  &component.ortho_size, 0.1f, 0.01f, 1000.0f);

      ImGui::ColorEdit4(PrefixLabel("Background").c_str(),
                        &component.background_color.r);
    }

    changed |= ImGui::DragFloat(PrefixLabel("Near Plane").c_str(),
                                &component.near_plane, 0.1f);

    changed |= ImGui::DragFloat(PrefixLabel("Far Plane").c_str(),
                                &component.far_plane, 0.1f);

    ImGui::Checkbox(PrefixLabel("Enabled").c_str(), &component.enabled);

    changed |= ImGui::DragFloat4(PrefixLabel("View").c_str(), &component.view.x,
                                 0.01f, 0.0f, 1.0f, "%.2f");
    ImGui::SetItemTooltip(
        "The part of the window it fills: left, top, width, height");

    ImGui::Text("Viewport: %dx%d", static_cast<int>(component.viewport_size.x),
                static_cast<int>(component.viewport_size.y));

    if (changed) {
      component.Fit(entity.GetScene()->GetGameViewSize());
      component.view_changed = true;
    }

    ImGui::TreePop();
  }
  if (!visible) {
    entity.RemoveComponent<CameraComponent>();
    visible = true;
  }
}

void RenderScriptVariables(ScriptInstance* instance) {
  if (!instance) {
    return;
  }
  ScriptData& data = instance->script_data();
  for (FieldData& fd : data.fields() | std::views::values) {
    std::string label = PrefixLabel(fd.formatted_name().c_str());

    if (fd.is_network_var()) {
      // NetworkVariable<T> - render the inner value via registry
      MonoObject* net_var = nullptr;
      mono_field_get_value(instance->handle(), fd.field(), &net_var);
      if (!net_var) {
        ImGui::Text("%s: (null)", fd.formatted_name().c_str());
        continue;
      }

      MonoClass* net_var_class = mono_object_get_class(net_var);
      MonoClassField* val_field =
          mono_class_get_field_from_name(net_var_class, "value");
      MonoProperty* val_prop =
          mono_class_get_property_from_name(net_var_class, "Value");
      if (!val_field || !val_prop) {
        continue;
      }

      auto* desc = ScriptFieldTypeRegistry::Find(fd.inner_type_name());
      if (desc && desc->Render) {
        desc->Render(net_var, val_field, val_prop, label);
      } else {
        ImGui::Text("%s: %s (no renderer)",
                    fd.formatted_name().c_str(),
                    fd.inner_type_name().c_str());
      }
    } else {
      auto* desc = ScriptFieldTypeRegistry::Find(fd.type_name());
      if (desc && desc->Render) {
        desc->Render(instance->handle(), fd.field(), nullptr, label);
      } else {
        ImGui::Text("%s: %s (unsupported)",
                    fd.formatted_name().c_str(),
                    fd.type_name().c_str());
      }
    }
  }
}

bool RenderBehaviorComponentImGui(BehaviorsComponent& component,
                                  IBehavior& behavior, Entity entity) {
  bool visible = true;
  if (editor::ui::section::ClosableTreeNode(behavior.GetEditorName().c_str(), &visible)) {
    bool enabled = behavior.IsEnabled();
    if (ImGui::Checkbox(PrefixLabel("Enabled").c_str(), &enabled)) {
      behavior.SetEnabled(enabled);
    }
    if (MonoBehavior* mono = dynamic_cast<MonoBehavior*>(&behavior)) {
      RenderScriptVariables(mono->script_instance());
    }

    ImGui::TreePop();
  }
  if (!visible) {
    behavior.End();
    // A copy, since the name goes with the behavior.
    component.behaviors_.erase(std::string(behavior.GetName()));
    visible = true;
    return true;
  }
  return false;
}

// Each script is a section of its own, so this component frames them itself
// instead of being framed as one (see RenderExistingComponents). Sharing one
// frame left every script after the first without an icon or a border, and
// filled the frame by the state of the last header alone.
// TOCHECK: written without running the editor.
void RenderComponentImGui(BehaviorsComponent& component, Entity entity) {
  for (const auto& entry : component.behaviors_) {
    bool removed = false;
    editor::ui::section::DrawerSection(ICON_LC_CODE, [&] {
      removed = RenderBehaviorComponentImGui(component, *entry.second, entity);
    });
    if (removed) {
      break;
    }
  }
}

void RenderComponentImGui(BoxColliderComponent& component, Entity entity) {
  bool visible = true;
  if (editor::ui::section::ClosableTreeNode("Box Collider", &visible)) {
    ImGui::DragFloat3(PrefixLabel("Offset").c_str(),
                      reinterpret_cast<float*>(&component.offset), 0.05f);
    ImGui::DragFloat3(PrefixLabel("Half Extents").c_str(),
                      reinterpret_cast<float*>(&component.half_extents), 0.05f,
                      0.0f, 1000.0f);
    ImGui::Checkbox(PrefixLabel("Is Trigger").c_str(), &component.is_trigger);
    ImGui::Checkbox(PrefixLabel("One Way").c_str(), &component.is_one_way);
    ImGui::TreePop();
  }
  if (!visible) {
    entity.RemoveComponent<BoxColliderComponent>();
    visible = true;
  }
}

void RenderComponentImGui(SphereColliderComponent& component, Entity entity) {
  bool visible = true;
  if (editor::ui::section::ClosableTreeNode("Sphere Collider", &visible)) {
    ImGui::DragFloat3(PrefixLabel("Offset").c_str(),
                      reinterpret_cast<float*>(&component.offset), 0.05f);
    ImGui::DragFloat(PrefixLabel("Radius").c_str(), &component.radius, 0.05f,
                     0.0f, 1000.0f);
    ImGui::Checkbox(PrefixLabel("Is Trigger").c_str(), &component.is_trigger);
    ImGui::Checkbox(PrefixLabel("One Way").c_str(), &component.is_one_way);
    ImGui::TreePop();
  }
  if (!visible) {
    entity.RemoveComponent<SphereColliderComponent>();
    visible = true;
  }
}

void RenderAddComponentImGui_BoxColliderComponent(Entity entity) {
  if (ImGui::MenuItem("Box Collider")) {
    entity.AddComponent<BoxColliderComponent>();
  }
}

void RenderAddComponentImGui_SphereColliderComponent(Entity entity) {
  if (ImGui::MenuItem("Sphere Collider")) {
    entity.AddComponent<SphereColliderComponent>();
  }
}

void RenderComponentImGui(CapsuleColliderComponent& component, Entity entity) {
  bool visible = true;
  if (editor::ui::section::ClosableTreeNode("Capsule Collider", &visible)) {
    ImGui::DragFloat3(PrefixLabel("Offset").c_str(), &component.offset.x,
                      0.01f);
    ImGui::DragFloat(PrefixLabel("Radius").c_str(), &component.radius, 0.01f,
                     0.01f, 100.0f);
    ImGui::DragFloat(PrefixLabel("Height").c_str(), &component.height, 0.01f,
                     0.01f, 100.0f);

    const char* axis_names[] = {"X", "Y", "Z"};
    int axis_idx = static_cast<int>(component.axis);
    if (ImGui::Combo(PrefixLabel("Axis").c_str(), &axis_idx, axis_names, 3)) {
      component.axis = static_cast<CapsuleAxis>(axis_idx);
    }

    ImGui::Checkbox(PrefixLabel("Is Trigger").c_str(), &component.is_trigger);
    ImGui::Checkbox(PrefixLabel("One Way").c_str(), &component.is_one_way);
    ImGui::TreePop();
  }
  if (!visible) {
    entity.RemoveComponent<CapsuleColliderComponent>();
    visible = true;
  }
}

void RenderAddComponentImGui_CapsuleColliderComponent(Entity entity) {
  if (ImGui::MenuItem("Capsule Collider") &&
      !entity.HasComponent<CapsuleColliderComponent>()) {
    entity.AddComponent<CapsuleColliderComponent>();
  }
}

void RenderComponentImGui(MeshColliderComponent& component, Entity entity) {
  bool visible = true;
  if (editor::ui::section::ClosableTreeNode("Mesh Collider", &visible)) {
    AssetDropField("Collider Asset", AssetType::MeshCollider,
                   component.collider_handle);

    // Show baked asset info
    if (component.collider_handle.IsValid()) {
      auto baked = Engine::asset_manager().Get<MeshColliderAssetData>(
          component.collider_handle);
      if (baked) {
        ImGui::TextDisabled("  %zu vertices, %zu triangles",
                            baked->vertices.size(), baked->indices.size() / 3);
      }
    }

    ImGui::DragFloat3(PrefixLabel("Offset").c_str(),
                      reinterpret_cast<float*>(&component.offset), 0.05f);
    ImGui::Checkbox(PrefixLabel("Is Trigger").c_str(), &component.is_trigger);
    ImGui::Checkbox(PrefixLabel("One Way").c_str(), &component.is_one_way);

    ImGui::TreePop();
  }
  if (!visible) {
    entity.RemoveComponent<MeshColliderComponent>();
    visible = true;
  }
}

void RenderAddComponentImGui_MeshColliderComponent(Entity entity) {
  if (ImGui::MenuItem("Mesh Collider") &&
      !entity.HasComponent<MeshColliderComponent>()) {
    entity.AddComponent<MeshColliderComponent>();
  }
}

void RenderComponentImGui(UIDocumentComponent& component, Entity entity) {
  bool visible = true;
  if (editor::ui::section::ClosableTreeNode("UI Document", &visible)) {
    AssetDropField("Document", AssetType::UIDocument,
                   component.document_handle);
    ImGui::Checkbox(PrefixLabel("Visible").c_str(), &component.visible);
    ImGui::TreePop();
  }
  if (!visible) {
    entity.RemoveComponent<UIDocumentComponent>();
    visible = true;
  }
}

void RenderAddComponentImGui_UIDocumentComponent(Entity entity) {
  if (ImGui::MenuItem("UI Document") &&
      !entity.HasComponent<UIDocumentComponent>()) {
    entity.AddComponent<UIDocumentComponent>();
    entity.AddComponent<RectangleTransformComponent>();
  }
}

void RenderComponentImGui(CharacterControllerComponent& component,
                          Entity entity) {
  bool visible = true;
  if (editor::ui::section::ClosableTreeNode("Character Controller", &visible)) {
    if (!entity.HasComponent<RigidBodyComponent>()) {
      ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.2f, 1.0f),
                         "Needs a Dynamic Rigid Body to do anything.");
    }

    ImGui::DragFloat(PrefixLabel("Max Speed").c_str(), &component.max_speed,
                     0.1f, 0.0f, 100.0f);
    ImGui::DragFloat(PrefixLabel("Acceleration").c_str(),
                     &component.acceleration, 1.0f, 0.0f, 1000.0f);
    ImGui::DragFloat(PrefixLabel("Air Acceleration").c_str(),
                     &component.air_acceleration, 1.0f, 0.0f, 1000.0f);
    ImGui::DragFloat(PrefixLabel("Jump Speed").c_str(), &component.jump_speed,
                     0.1f, 0.0f, 100.0f);

    ImGui::DragFloat(PrefixLabel("Upright Stiffness").c_str(),
                     &component.upright_stiffness, 1.0f, 0.0f, 1000.0f);
    if (ImGui::IsItemHovered()) {
      ImGui::SetTooltip(
          "Torque spring keeping the capsule vertical. Zero disables it, "
          "which is what you want if the rigid body locks X and Z rotation "
          "instead.");
    }
    ImGui::DragFloat(PrefixLabel("Upright Damping").c_str(),
                     &component.upright_damping, 0.1f, 0.0f, 100.0f);

    ImGui::DragFloat(PrefixLabel("Ground Check").c_str(),
                     &component.ground_check_distance, 0.01f, 0.01f, 5.0f);
    ImGui::DragFloat(PrefixLabel("Max Slope").c_str(),
                     &component.max_slope_degrees, 1.0f, 0.0f, 89.0f);
    ImGui::Checkbox(PrefixLabel("Inherit Platform Velocity").c_str(),
                    &component.inherit_platform_velocity);

    ImGui::Separator();
    ImGui::TextDisabled("Grounded: %s", component.grounded ? "yes" : "no");

    ImGui::TreePop();
  }
  if (!visible) {
    entity.RemoveComponent<CharacterControllerComponent>();
    visible = true;
  }
}

void RenderAddComponentImGui_CharacterControllerComponent(Entity entity) {
  if (ImGui::MenuItem("Character Controller") &&
      !entity.HasComponent<CharacterControllerComponent>()) {
    entity.AddComponent<CharacterControllerComponent>();
  }
}

void RenderComponentImGui(ConstraintComponent& component, Entity entity) {
  bool visible = true;
  if (editor::ui::section::ClosableTreeNode("Constraint", &visible)) {
    const char* types[] = {"Fixed", "Point", "Distance", "Hinge", "Slider"};
    int type_idx = (int)component.type;
    // The target is stored as a UUID so it survives saving; show the name.
    std::string target_name = "<World>";
    entt::entity target = entity.GetScene()->FindEntityByUUID(component.target);
    if (target != entt::null) {
      target_name =
          entity.GetScene()->GetComponent<TagComponent>(target).name;
    }

    // Anchor B means something else after the type or the target changes, so
    // each such edit puts it back where the type wants it.
    // TOCHECK: written without running the editor. ResetAnchorB and
    // MeetAnchors themselves are tested.
    const TransformComponent& own_transform =
        entity.GetComponent<TransformComponent>();
    if (ImGui::Combo(PrefixLabel("Type").c_str(), &type_idx, types, 5)) {
      component.type = (ConstraintType)type_idx;
      component.ResetAnchorB(
          own_transform,
          target != entt::null
              ? &entity.GetScene()->GetComponent<TransformComponent>(target)
              : nullptr);
    }
    ImGui::Text("Target");
    ImGui::SameLine();
    ImGui::TextDisabled("%s", target_name.c_str());
    if (ImGui::IsItemHovered()) {
      ImGui::SetTooltip(
          "Drag an entity from the hierarchy onto this row to retarget. "
          "No target constrains to the world instead.");
    }
    if (ImGui::BeginDragDropTarget()) {
      const ImGuiPayload* payload =
          ImGui::AcceptDragDropPayload("SceneHierarchy Entity");
      if (payload && payload->DataSize == sizeof(editor::HierarchyDragPayload)) {
        auto* drag = static_cast<const editor::HierarchyDragPayload*>(payload->Data);
        Entity dropped = drag->entity_ref.Resolve();
        // Constraining a body to itself would be meaningless.
        if (dropped && dropped != entity) {
          component.target = dropped.GetComponent<IdComponent>().Id;
          component.ResetAnchorB(own_transform,
                                 &dropped.GetComponent<TransformComponent>());
        }
      }
      ImGui::EndDragDropTarget();
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("Clear##constraint_target")) {
      component.target = urkern::UUID();
      component.ResetAnchorB(own_transform, nullptr);
    }

    if (ImGui::DragFloat3(PrefixLabel("Anchor A").c_str(),
                          &component.anchor_a.x, 0.01f)) {
      component.needs_rebuild = true;
    }
    if (ImGui::DragFloat3(PrefixLabel("Anchor B").c_str(),
                          &component.anchor_b.x, 0.01f)) {
      component.needs_rebuild = true;
    }
    if (ImGui::IsItemHovered()) {
      ImGui::SetTooltip(target != entt::null
                            ? "In the target's local space."
                            : "A world position while there is no target.");
    }
    if (ImGui::SmallButton("Move B onto A##constraint_meet")) {
      const TransformComponent* target_transform =
          target != entt::null
              ? &entity.GetScene()->GetComponent<TransformComponent>(target)
              : nullptr;
      component.MeetAnchors(own_transform, target_transform);
    }
    if (ImGui::IsItemHovered()) {
      ImGui::SetTooltip(
          "Puts anchor B where anchor A is right now, so the constraint "
          "starts at rest. Anchors that are apart get pulled together, by "
          "every type except Distance.");
    }

    if (component.type == ConstraintType::Distance) {
      if (ImGui::DragFloat(PrefixLabel("Min Distance").c_str(),
                           &component.min_distance, 0.01f, -1.0f, 1000.0f)) {
        component.needs_rebuild = true;
      }
      if (ImGui::DragFloat(PrefixLabel("Max Distance").c_str(),
                           &component.max_distance, 0.01f, -1.0f, 1000.0f)) {
        component.needs_rebuild = true;
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Negative means the distance the anchors start at.");
      }
    }

    if (component.type == ConstraintType::Hinge ||
        component.type == ConstraintType::Slider) {
      if (ImGui::DragFloat3(PrefixLabel("Axis").c_str(), &component.axis.x,
                            0.01f)) {
        component.needs_rebuild = true;
      }
      if (ImGui::DragFloat(PrefixLabel("Limit Min").c_str(),
                           &component.limit_min, 0.1f)) {
        component.needs_rebuild = true;
      }
      if (ImGui::DragFloat(PrefixLabel("Limit Max").c_str(),
                           &component.limit_max, 0.1f)) {
        component.needs_rebuild = true;
      }
    }

    if (component.type != ConstraintType::Fixed &&
        component.type != ConstraintType::Point) {
      if (ImGui::DragFloat(PrefixLabel("Spring Frequency").c_str(),
                           &component.spring_frequency, 0.1f, 0.0f, 120.0f)) {
        component.needs_rebuild = true;
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip(
            "Oscillation rate in Hz. Zero keeps the limit hard; above zero "
            "the constraint behaves as a spring.");
      }
      if (ImGui::DragFloat(PrefixLabel("Spring Damping").c_str(),
                           &component.spring_damping, 0.01f, 0.0f, 10.0f)) {
        component.needs_rebuild = true;
      }
    }

    ImGui::DragFloat(PrefixLabel("Break Force").c_str(), &component.break_force,
                     1.0f, 0.0f, 1000000.0f);
    if (ImGui::IsItemHovered()) {
      ImGui::SetTooltip("Newtons. Zero never breaks.");
    }
    ImGui::Checkbox(PrefixLabel("Enabled").c_str(), &component.enabled);

    if (component.broken) {
      ImGui::TextDisabled("Broken");
      ImGui::SameLine();
      if (ImGui::SmallButton("Reset##constraint_broken")) {
        component.broken = false;
        component.needs_rebuild = true;
      }
    }
    ImGui::TreePop();
  }
  if (!visible) {
    entity.RemoveComponent<ConstraintComponent>();
    visible = true;
  }
}

void RenderAddComponentImGui_ConstraintComponent(Entity entity) {
  if (ImGui::MenuItem("Constraint") &&
      !entity.HasComponent<ConstraintComponent>()) {
    // A new one pins the entity to the world where it stands. With anchor B
    // left at the world origin it would be dragged there instead.
    entity.AddComponent<ConstraintComponent>().ResetAnchorB(
        entity.GetComponent<TransformComponent>(), nullptr);
  }
}

void RenderComponentImGui(RigidBodyComponent& component, Entity entity) {
  bool visible = true;
  if (editor::ui::section::ClosableTreeNode("Rigid Body", &visible)) {
    const char* types[] = {"Static", "Kinematic", "Dynamic"};
    int type_idx = (int)component.type;
    if (ImGui::Combo(PrefixLabel("Type").c_str(), &type_idx, types, 3)) {
      component.type = (RigidBodyType)type_idx;
      component.needs_recreate = true;
    }
    if (component.type == RigidBodyType::Dynamic) {
      float mass = component.mass;
      if (ImGui::DragFloat(PrefixLabel("Mass").c_str(), &mass, 0.1f, 0.01f,
                           10000.0f)) {
        component.SetMassRuntime(mass);
      }
    }
    {
      float friction = component.friction;
      if (ImGui::DragFloat(PrefixLabel("Friction").c_str(), &friction, 0.01f,
                           0.0f, 1.0f)) {
        component.SetFrictionRuntime(friction);
      }
    }
    {
      float restitution = component.restitution;
      if (ImGui::DragFloat(PrefixLabel("Restitution").c_str(), &restitution,
                           0.01f, 0.0f, 1.0f)) {
        component.SetRestitutionRuntime(restitution);
      }
    }
    {
      float linear_damping = component.linear_damping;
      if (ImGui::DragFloat(PrefixLabel("Linear Damping").c_str(),
                           &linear_damping, 0.01f, 0.0f, 1.0f)) {
        component.SetLinearDampingRuntime(linear_damping);
      }
    }
    {
      float angular_damping = component.angular_damping;
      if (ImGui::DragFloat(PrefixLabel("Angular Damping").c_str(),
                           &angular_damping, 0.01f, 0.0f, 1.0f)) {
        component.SetAngularDampingRuntime(angular_damping);
      }
    }
    if (component.type != RigidBodyType::Static) {
      const char* qualities[] = {"Discrete", "Linear Cast"};
      int quality_idx = (int)component.motion_quality;
      if (ImGui::Combo(PrefixLabel("Motion Quality").c_str(), &quality_idx,
                       qualities, 2)) {
        component.SetMotionQualityRuntime((MotionQuality)quality_idx);
      }
      if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip(
            "Linear Cast sweeps the shape each step so a fast body cannot "
            "tunnel through thin geometry. Costs more than Discrete.");
      }
    }
    ImGui::Text("Freeze Position");
    ImGui::SameLine();
    ImGui::Checkbox("X##fp", &component.lock_position_x);
    ImGui::SameLine();
    ImGui::Checkbox("Y##fp", &component.lock_position_y);
    ImGui::SameLine();
    ImGui::Checkbox("Z##fp", &component.lock_position_z);

    ImGui::Text("Freeze Rotation");
    ImGui::SameLine();
    ImGui::Checkbox("X##fr", &component.lock_rotation_x);
    ImGui::SameLine();
    ImGui::Checkbox("Y##fr", &component.lock_rotation_y);
    ImGui::SameLine();
    ImGui::Checkbox("Z##fr", &component.lock_rotation_z);

    ImGui::TreePop();
  }
  if (!visible) {
    entity.RemoveComponent<RigidBodyComponent>();
    visible = true;
  }
}

void RenderAddComponentImGui_RigidBodyComponent(Entity entity) {
  if (ImGui::MenuItem("Rigid Body")) {
    entity.AddComponent<RigidBodyComponent>();
  }
}

// Canvas / UI components

void RenderComponentImGui(RectangleTransformComponent& component,
                          Entity entity) {
  bool visible = true;
  if (editor::ui::section::ClosableTreeNode("Rectangle Transform", &visible)) {
    bool changed = false;
    changed |=
        ImGui::DragFloat2(PrefixLabel("Position").c_str(),
                          reinterpret_cast<float*>(&component.position), 0.5f);
    changed |= ImGui::DragFloat(PrefixLabel("Rotation").c_str(),
                                &component.rotation, 0.5f);
    changed |=
        ImGui::DragFloat2(PrefixLabel("Size").c_str(),
                          reinterpret_cast<float*>(&component.size), 0.5f);
    changed |=
        ImGui::DragFloat2(PrefixLabel("Scale").c_str(),
                          reinterpret_cast<float*>(&component.scale), 0.01f);

    const char* anchors[] = {"Top Left",    "Top Center",    "Top Right",
                             "Middle Left", "Middle Center", "Middle Right",
                             "Bottom Left", "Bottom Center", "Bottom Right",
                             "Stretch All"};
    int anchor_idx = static_cast<int>(component.anchor);
    if (ImGui::Combo(PrefixLabel("Anchor").c_str(), &anchor_idx, anchors, 10)) {
      component.anchor = static_cast<AnchorPreset>(anchor_idx);
      changed = true;
    }

    int pivot_idx = static_cast<int>(component.pivot);
    if (ImGui::Combo(PrefixLabel("Pivot").c_str(), &pivot_idx, anchors, 10)) {
      component.pivot = static_cast<AnchorPreset>(pivot_idx);
      changed = true;
    }

    const char* size_modes[] = {"Fixed", "Percent"};
    int smx = static_cast<int>(component.size_mode_x);
    if (ImGui::Combo(PrefixLabel("Size Mode X").c_str(), &smx, size_modes, 2)) {
      component.size_mode_x = static_cast<SizeMode>(smx);
      changed = true;
    }
    int smy = static_cast<int>(component.size_mode_y);
    if (ImGui::Combo(PrefixLabel("Size Mode Y").c_str(), &smy, size_modes, 2)) {
      component.size_mode_y = static_cast<SizeMode>(smy);
      changed = true;
    }

    changed |=
        ImGui::DragFloat4(PrefixLabel("Padding").c_str(),
                          reinterpret_cast<float*>(&component.padding), 0.5f);
    changed |=
        ImGui::DragFloat4(PrefixLabel("Margin").c_str(),
                          reinterpret_cast<float*>(&component.margin), 0.5f);

    ImGui::TextDisabled("Computed: (%.0f, %.0f) %.0fx%.0f",
                        component.computed_position.x,
                        component.computed_position.y,
                        component.computed_size.x, component.computed_size.y);

    /*if (changed) {
      component.is_changed = true;
    }*/
    ImGui::TreePop();
  }
  if (!visible) {
    entity.RemoveComponent<RectangleTransformComponent>();
    visible = true;
  }
}

static void EnsureRectangleTransform(Entity entity,
                                     bool default_zero_size = false) {
  if (!entity.HasComponent<RectangleTransformComponent>()) {
    auto& transform = entity.AddComponent<RectangleTransformComponent>();
    if (default_zero_size) {
      transform.size = {0, 0};  // auto sized
    }
  }
}

void RenderComponentImGui(CanvasComponent& component, Entity entity) {
  bool visible = true;
  if (editor::ui::section::ClosableTreeNode("Canvas", &visible)) {
    const char* render_modes[] = {"Screen Space - Overlay",
                                  "Screen Space - Camera", "World Space"};
    int rm = static_cast<int>(component.render_mode);
    if (ImGui::Combo(PrefixLabel("Render Mode").c_str(), &rm, render_modes,
                     3)) {
      component.render_mode = static_cast<CanvasRenderMode>(rm);
    }

    if (component.render_mode == CanvasRenderMode::ScreenSpaceCamera) {
      ImGui::DragFloat(PrefixLabel("Plane Distance").c_str(),
                       &component.plane_distance, 0.1f, 0.1f, 1000.0f);

      // Camera entity picker - show combo of all entities with CameraComponent
      {
        Scene* s = entity.GetScene();
        std::string current_name = "(None)";
        if (component.camera_entity != entt::null && s &&
            s->HasComponent<TagComponent>(component.camera_entity)) {
          current_name =
              s->GetComponent<TagComponent>(component.camera_entity).name;
        }
        if (ImGui::BeginCombo(PrefixLabel("Camera").c_str(),
                              current_name.c_str())) {
          if (ImGui::Selectable("(None)",
                                component.camera_entity == entt::null)) {
            component.camera_entity = entt::null;
          }
          if (s) {
            for (auto cam_entity : s->GetAllEntitiesWith<CameraComponent>()) {
              auto& tag = s->GetComponent<TagComponent>(cam_entity);
              bool selected = (cam_entity == component.camera_entity);
              if (ImGui::Selectable(tag.name.c_str(), selected)) {
                component.camera_entity = cam_entity;
              }
            }
          }
          ImGui::EndCombo();
        }
      }
    }
    // WorldSpace size is controlled by CanvasScaler.reference_pixels_per_unit

    ImGui::SeparatorText("Layout");
    const char* directions[] = {"None", "Row", "Column"};
    int dir = static_cast<int>(component.direction);
    if (ImGui::Combo(PrefixLabel("Direction").c_str(), &dir, directions, 3)) {
      component.direction = static_cast<LayoutDirection>(dir);
    }

    const char* alignments[] = {"Start", "Center", "End"};
    int align = static_cast<int>(component.alignment);
    if (ImGui::Combo(PrefixLabel("Alignment").c_str(), &align, alignments, 3)) {
      component.alignment = static_cast<ChildAlignment>(align);
    }

    ImGui::DragFloat(PrefixLabel("Spacing").c_str(), &component.spacing, 0.5f);
    ImGui::DragFloat(PrefixLabel("Start Spacing").c_str(),
                     &component.start_spacing, 0.5f);
    ImGui::DragFloat(PrefixLabel("End Spacing").c_str(), &component.end_spacing,
                     0.5f);
    ImGui::InputInt(PrefixLabel("Sort Order").c_str(), &component.sort_order);

    ImGui::SeparatorText("Input");
    ImGui::InputInt(PrefixLabel("Player Index").c_str(),
                    &component.player_index);
    component.player_index = std::clamp(component.player_index, 0, 3);
    ImGui::TreePop();
  }
  if (!visible) {
    entity.RemoveComponent<CanvasComponent>();
    visible = true;
  }
}

void RenderComponentImGui(CanvasScalerComponent& component, Entity entity) {
  bool visible = true;
  if (editor::ui::section::ClosableTreeNode("Canvas Scaler", &visible)) {
    // Check if the parent canvas is WorldSpace
    bool is_world_space = false;
    if (entity.HasComponent<CanvasComponent>()) {
      is_world_space = entity.GetComponent<CanvasComponent>().render_mode ==
                       CanvasRenderMode::WorldSpace;
    }

    if (is_world_space) {
      // WorldSpace mode: show pixels-per-unit instead of scale mode
      ImGui::InputFloat2(PrefixLabel("Reference Resolution").c_str(),
                         glm::value_ptr(component.reference_resolution),
                         "%.0f", ImGuiInputTextFlags_EnterReturnsTrue);
      ImGui::DragFloat(PrefixLabel("Ref Pixels Per Unit").c_str(),
                       &component.reference_pixels_per_unit, 1.0f, 1.0f,
                       1000.0f);
    } else {
      const char* modes[] = {"Constant Pixel Size", "Scale With Screen Size"};
      int mode = static_cast<int>(component.scale_mode);
      if (ImGui::Combo(PrefixLabel("Scale Mode").c_str(), &mode, modes, 2)) {
        component.scale_mode = static_cast<ScaleMode>(mode);
      }
      if (component.scale_mode == ScaleMode::ScaleWithScreenSize) {
        ImGui::InputFloat2(PrefixLabel("Reference Resolution").c_str(),
                           glm::value_ptr(component.reference_resolution),
                           "%.0f");
        ImGui::SliderFloat(PrefixLabel("Match").c_str(),
                           &component.match_width_or_height, 0.0f, 1.0f,
                           "Width %.2f Height");
      }
    }
    ImGui::TreePop();
  }
  if (!visible) {
    entity.RemoveComponent<CanvasScalerComponent>();
    visible = true;
  }
}

void RenderAddComponentImGui_CanvasScalerComponent(Entity entity) {
  if (ImGui::MenuItem("Canvas Scaler")) {
    entity.AddComponent<CanvasScalerComponent>();
  }
}

void RenderAddComponentImGui_CanvasComponent(Entity entity) {
  if (ImGui::MenuItem("Canvas")) {
    entity.AddComponent<CanvasComponent>();
    EnsureRectangleTransform(entity, true);
  }
}

void RenderAddComponentImGui_RectangleTransformComponent(Entity entity) {
  if (ImGui::MenuItem("Rectangle Transform")) {
    entity.AddComponent<RectangleTransformComponent>();
  }
}

void RenderComponentImGui(AnimatorComponent& component, Entity entity) {
  bool visible = true;
  if (editor::ui::section::ClosableTreeNode("Animator", &visible)) {
    AssetDropField("Controller", AssetType::AnimController,
                   component.controller_handle);
    ImGui::Checkbox(PrefixLabel("Playing").c_str(), &component.playing);
    ImGui::DragFloat(PrefixLabel("Speed").c_str(), &component.playback_speed,
                     0.01f, -10.0f, 10.0f);

    AnimationPlayer& player = component.player;
    size_t layers =
        player.controller() ? player.controller()->layers.size() : 0;
    for (size_t i = 0; i < layers; i++) {
      ImGui::Text("%s: %s", player.controller()->layers[i].name.c_str(),
                  player.CurrentState(i).c_str());
      float progress = player.TransitionProgress(i);
      if (progress < 1.0f) {
        ImGui::ProgressBar(progress, ImVec2(-1, 0), "Blending...");
      }
    }
    if (entity.HasComponent<SkeletalAnimRuntime>()) {
      auto& skel = entity.GetComponent<SkeletalAnimRuntime>();
      ImGui::TextDisabled("Bones: %zu  Nodes: %zu", skel.bone_matrices.size(),
                          skel.node_transforms.size());
    }

    // Show sprite frame info if sprite runtime is active
    if (entity.HasComponent<SpriteAnimRuntime>()) {
      auto& spr = entity.GetComponent<SpriteAnimRuntime>();
      ImGui::TextDisabled("Frame: %u", spr.current_frame_index);
    }

    // Parameters
    if (ImGui::TreeNode("Parameters")) {
      for (auto& [name, param] : player.parameters) {
        ImGui::PushID(name.c_str());
        ImGui::Text("%s", name.c_str());
        ImGui::SameLine();
        switch (param.type) {
          case AnimParamType::Bool:
            ImGui::Checkbox("##val", &param.b);
            break;
          case AnimParamType::Int:
            ImGui::InputInt("##val", &param.i);
            break;
          case AnimParamType::Float:
            ImGui::DragFloat("##val", &param.f, 0.01f);
            break;
          case AnimParamType::Trigger:
            if (ImGui::Button(param.b ? "ON" : "Fire")) {
              param.b = true;
            }
            break;
        }
        ImGui::PopID();
      }
      ImGui::TreePop();
    }
    ImGui::TreePop();
  }
  if (!visible) {
    entity.RemoveComponent<AnimatorComponent>();
    visible = true;
  }
}

void RenderComponentImGui(BoneAttachmentComponent& component, Entity entity) {
  bool visible = true;
  if (editor::ui::section::ClosableTreeNode("Bone Attachment", &visible)) {
    ImGui::InputText(PrefixLabel("Bone").c_str(), &component.bone);
    ImGui::TreePop();
  }
  if (!visible) {
    entity.RemoveComponent<BoneAttachmentComponent>();
  }
}

void RenderAddComponentImGui_BoneAttachmentComponent(Entity entity) {
  if (ImGui::MenuItem("Bone Attachment") &&
      !entity.HasComponent<BoneAttachmentComponent>()) {
    entity.AddComponent<BoneAttachmentComponent>();
  }
}

void RenderAddComponentImGui_AnimatorComponent(Entity entity) {
  if (ImGui::MenuItem("Animator")) {
    entity.AddComponent<AnimatorComponent>();
  }
}

// --- MeshRendererComponent ---

void RenderComponentImGui(MeshRendererComponent& component, Entity entity) {
  bool visible = true;
  if (editor::ui::section::ClosableTreeNode("Mesh Renderer", &visible)) {
    ImGui::Checkbox(PrefixLabel("Rendering").c_str(),
                    &component.enable_rendering);
    ImGui::Checkbox(PrefixLabel("Receive Shadows").c_str(),
                    &component.receive_shadows);

    // Model selector
    AssetDropField("Model", AssetType::Model, component.model_handle);

    // Mesh index (for multi-mesh models)
    if (component.model_handle.IsValid()) {
      auto model = Engine::asset_manager().Get<Model>(component.model_handle);
      if (model && model->meshes.size() > 1) {
        int mesh_count = static_cast<int>(model->meshes.size());
        ImGui::SliderInt(PrefixLabel("Mesh Index").c_str(),
                         &component.mesh_index, 0, mesh_count - 1);
      }
    }

    // Material
    AssetDropField("Material", AssetType::Material, component.material_handle);

    ImGui::TreePop();
  }
  if (!visible) {
    entity.RemoveComponent<MeshRendererComponent>();
    visible = true;
  }
}

// --- SkinnedMeshRendererComponent ---

void RenderComponentImGui(SkinnedMeshRendererComponent& component,
                          Entity entity) {
  bool visible = true;
  if (editor::ui::section::ClosableTreeNode("Skinned Mesh Renderer", &visible)) {
    ImGui::Checkbox(PrefixLabel("Rendering").c_str(),
                    &component.enable_rendering);
    ImGui::Checkbox(PrefixLabel("Receive Shadows").c_str(),
                    &component.receive_shadows);

    if (component.model_handle.IsValid()) {
      const auto* meta =
          Engine::asset_manager().GetMetadata(component.model_handle);
      ImGui::TextDisabled("Model: %s", meta ? meta->name.c_str() : "???");
    }
    ImGui::TextDisabled("Mesh Index: %d", component.mesh_index);

    if (component.skeleton_root != entt::null) {
      ImGui::TextDisabled("Skeleton Root: %u",
                          static_cast<uint32_t>(component.skeleton_root));
    } else {
      ImGui::TextColored(ImVec4(1, 0.3f, 0.3f, 1), "No Skeleton Root");
    }

    AssetDropField("Material", AssetType::Material, component.material_handle);

    ImGui::TreePop();
  }
  if (!visible) {
    entity.RemoveComponent<SkinnedMeshRendererComponent>();
    visible = true;
  }
}

void RenderAddComponentImGui_MeshRendererComponent(Entity entity) {
  if (ImGui::MenuItem("Mesh Renderer") &&
      !entity.HasComponent<MeshRendererComponent>()) {
    entity.AddComponent<MeshRendererComponent>();
  }
}

void RenderAddComponentImGui_SkinnedMeshRendererComponent(Entity entity) {
  if (ImGui::MenuItem("Skinned Mesh Renderer") &&
      !entity.HasComponent<SkinnedMeshRendererComponent>()) {
    entity.AddComponent<SkinnedMeshRendererComponent>();
  }
}

void RenderAddComponentImGui_LightPointComponent(Entity entity) {
  if (ImGui::MenuItem("Point Light")) {
    entity.AddComponent<LightPointComponent>();
  }
}

void RenderAddComponentImGui_LightDirectComponent(Entity entity) {
  if (ImGui::MenuItem("Directional Light")) {
    entity.AddComponent<LightDirectComponent>();
  }
}

void RenderAddComponentImGui_CameraComponent(Entity entity) {
  if (ImGui::MenuItem("Camera")) {
    auto& component = entity.AddComponent<CameraComponent>();
    component.viewport_size = {1920, 1080};
    component.aspect_ratio = 1920.0f / 1080.0f;
    Engine::renderer()->SetupCameraComponent(component);
  }
}

static entt::entity addMonoScriptEntityId = entt::null;
static bool shouldOpenMonoScriptPopup = false;

void RenderAddComponentImGui_BehaviorsComponent(Entity entity) {
  if (ImGui::MenuItem("Script")) {
    addMonoScriptEntityId = entity.handle();
    shouldOpenMonoScriptPopup = true;
  }
}

void RenderModalComponentImGui_BehaviorsComponent(Entity entity) {
  if (entity.handle() != addMonoScriptEntityId) {
    return;
  }

  if (shouldOpenMonoScriptPopup) {
    ImGui::OpenPopup("Add Script");
    shouldOpenMonoScriptPopup = false;
  }

  static int currentScriptIndex = 0;
  bool open = true;
  if (ImGui::BeginPopupModal("Add Script", &open,
                             ImGuiWindowFlags_AlwaysAutoResize)) {
    // Build combined list: native behaviors + C# scripts
    std::vector<std::string> all_scripts;
    std::vector<bool> is_native;

    const auto& native_names = Engine::behavior_registry().GetNames();
    for (const auto& name : native_names) {
      all_scripts.push_back(name + " (C++)");
      is_native.push_back(true);
    }
    const std::vector<std::string>& cs_names =
        Engine::script_manager().script_names();
    for (const auto& name : cs_names) {
      all_scripts.push_back(name + " (C#)");
      is_native.push_back(false);
    }

    if (!all_scripts.empty()) {
      if (currentScriptIndex >= static_cast<int>(all_scripts.size())) {
        currentScriptIndex = 0;
      }
      ImGui::Combo(
          "Script", &currentScriptIndex,
          [](void* data, int idx) -> const char* {
            const auto& names =
                *static_cast<const std::vector<std::string>*>(data);
            if (idx < 0 || idx >= static_cast<int>(names.size())) {
              return nullptr;
            }
            return names[idx].c_str();
          },
          (void*)&all_scripts, static_cast<int>(all_scripts.size()));
    } else {
      ImGui::TextDisabled("No scripts found.");
    }

    if (ImGui::Button("Add") && !all_scripts.empty()) {
      if (!entity.HasComponent<BehaviorsComponent>()) {
        entity.AddComponent<BehaviorsComponent>();
      }

      auto& bc = entity.GetComponent<BehaviorsComponent>();
      if (is_native[currentScriptIndex]) {
        const std::string& name = native_names[currentScriptIndex];
        NativeBehavior* native =
            Engine::behavior_registry().Create(name, entity);
        if (native) {
          bc.behaviors_.insert_or_assign(name,
                                         std::unique_ptr<IBehavior>(native));
        }
      } else {
        int cs_idx = currentScriptIndex - static_cast<int>(native_names.size());
        bc.AddBehavior<MonoBehavior>(entity, cs_names[cs_idx]);
      }
      ImGui::CloseCurrentPopup();
    }

    ImGui::SameLine();
    if (ImGui::Button("Cancel")) {
      ImGui::CloseCurrentPopup();
    }

    ImGui::EndPopup();
  }

  if (!open) {
    addMonoScriptEntityId = entt::null;
  }
}

// ComponentUiRegistry backing storage. Kept here (not in the header) so the
// map/vector don't need to be visible to every TU that just wants to query.
namespace {
std::unordered_map<std::type_index, ComponentDesc>& RegistryMap() {
  static std::unordered_map<std::type_index, ComponentDesc> m;
  return m;
}
std::vector<std::type_index>& RegistryOrder() {
  static std::vector<std::type_index> v;
  return v;
}
}  // namespace

void ComponentUiRegistry::Install(std::type_index type, ComponentDesc desc) {
  // Without its registry entry a component's edits record no undo step, and
  // nothing else would say so. The id is the one inspector entry with none.
  if (!desc.type && type != std::type_index(typeid(IdComponent))) {
    LOG_WARN(
        "Inspector component '{}' is not in the component registry, so its "
        "edits cannot be undone",
        desc.display_name);
  }
  auto& map = RegistryMap();
  auto& order = RegistryOrder();
  if (!map.contains(type)) {
    order.push_back(type);
  }
  map[type] = std::move(desc);
}

const ComponentDesc* ComponentUiRegistry::Get(std::type_index type) {
  auto& map = RegistryMap();
  auto it = map.find(type);
  return it == map.end() ? nullptr : &it->second;
}

const std::vector<std::type_index>& ComponentUiRegistry::All() {
  return RegistryOrder();
}

void RenderComponentImGui(AudioSourceComponent& component, Entity entity) {
  bool visible = true;
  if (!editor::ui::section::ClosableTreeNode("Audio Source", &visible)) {
    if (!visible) {
      entity.RemoveComponent<AudioSourceComponent>();
      visible = true;
    }
    return;
  }

  // Default clip (asset handle, drag-drop)
  std::string display = "(None)";
  if (component.clip.IsValid()) {
    const auto* meta = Engine::asset_manager().GetMetadata(component.clip);
    if (meta) {
      display = meta->name;
    }
  }
  ImGui::InputText(PrefixLabel("Clip").c_str(), &display,
                   ImGuiInputTextFlags_ReadOnly);

  if (ImGui::BeginDragDropTarget()) {
    AssetHandle dropped = AcceptAssetDragDrop(AssetType::Audio);
    if (dropped.IsValid()) {
      component.clip = dropped;
    }
    ImGui::EndDragDropTarget();
  }

  if (component.clip.IsValid()) {
    ImGui::SameLine();
    if (ImGui::SmallButton("X##clearclip")) {
      if (component.playing_handle_.IsValid()) {
        Engine::audio().Stop(component.playing_handle_);
        component.playing_handle_ = {};
      }
      component.clip = {};
    }
  }

  // Bus
  const char* bus_names[] = {"Master", "SFX", "Music", "Ambience"};
  int bus_idx = static_cast<int>(component.bus);
  if (ImGui::Combo(PrefixLabel("Bus").c_str(), &bus_idx, bus_names,
                   IM_ARRAYSIZE(bus_names))) {
    component.bus = static_cast<AudioBus>(bus_idx);
  }

  ImGui::SliderFloat(PrefixLabel("Volume").c_str(), &component.volume, 0.0f,
                     1.0f);

  ImGui::SliderFloat(PrefixLabel("Pitch").c_str(), &component.pitch, 0.1f,
                     3.0f);

  ImGui::SliderFloat(PrefixLabel("Spatial Blend").c_str(),
                     &component.spatial_blend, 0.0f, 1.0f,
                     component.spatial_blend < 0.01f
                         ? "2D"
                         : (component.spatial_blend > 0.99f ? "3D" : "%.2f"));

  ImGui::Checkbox(PrefixLabel("Loop").c_str(), &component.loop);

  ImGui::Checkbox(PrefixLabel("Play On Start").c_str(),
                  &component.play_on_start);

  ImGui::Checkbox(PrefixLabel("Mute").c_str(), &component.mute);

  if (component.spatial_blend > 0.0f) {
    ImGui::DragFloat(PrefixLabel("Min Distance").c_str(),
                     &component.min_distance, 0.1f, 0.0f, 1000.0f);

    ImGui::DragFloat(PrefixLabel("Max Distance").c_str(),
                     &component.max_distance, 1.0f, 0.0f, 10000.0f);
  }

  // Preview buttons
  if (component.clip.IsValid()) {
    if (Engine::audio().IsPlaying(component.playing_handle_)) {
      if (ImGui::Button("Stop")) {
        Engine::audio().Stop(component.playing_handle_);
        component.playing_handle_ = {};
      }
    } else {
      if (ImGui::Button("Preview")) {
        SoundParams params;
        params.bus = component.bus;
        params.volume = component.volume;
        params.pitch = component.pitch;
        params.loop = component.loop;
        params.spatial_blend = 0.0f;  // preview always 2D
        component.playing_handle_ =
            Engine::audio().Play(component.clip, params);
      }
    }
  }

  ImGui::TreePop();
}

void RenderAddComponentImGui_AudioSourceComponent(Entity entity) {
  if (ImGui::MenuItem("Audio Source") &&
      !entity.HasComponent<AudioSourceComponent>()) {
    entity.AddComponent<AudioSourceComponent>();
  }
}

void RenderComponentImGui(SpriteRendererComponent& component, Entity entity) {
  bool visible = true;
  if (!editor::ui::section::ClosableTreeNode("Sprite Renderer", &visible)) {
    if (!visible) {
      entity.RemoveComponent<SpriteRendererComponent>();
      visible = true;
    }
    return;
  }

  AssetDropField("Sprite", AssetType::Sprite, component.sprite_handle_);

  // Visual properties
  ImGui::Checkbox(PrefixLabel("Flip X").c_str(), &component.flip_x_);

  ImGui::SameLine();
  ImGui::Checkbox("Flip Y", &component.flip_y_);

  ImGui::ColorEdit4(PrefixLabel("Tint").c_str(), &component.tint_.r);

  int sort = component.sort_layer_;
  if (ImGui::InputInt(PrefixLabel("Sort Layer").c_str(), &sort)) {
    component.sort_layer_ = static_cast<uint8_t>(std::clamp(sort, 0, 255));
  }

  ImGui::DragFloat2(PrefixLabel("Pivot").c_str(), &component.pivot_.x, 0.01f,
                    0.0f, 1.0f);

  ImGui::TreePop();
}

void RenderAddComponentImGui_SpriteRendererComponent(Entity entity) {
  if (ImGui::MenuItem("Sprite Renderer") &&
      !entity.HasComponent<SpriteRendererComponent>()) {
    entity.AddComponent<SpriteRendererComponent>();
  }
}

void RenderComponentImGui(BillboardRendererComponent& component,
                          Entity entity) {
  bool visible = true;
  if (!editor::ui::section::ClosableTreeNode("Billboard Renderer", &visible)) {
    if (!visible) {
      entity.RemoveComponent<BillboardRendererComponent>();
      visible = true;
    }
    return;
  }

  if (AssetDropField("Texture", AssetType::Texture, component.texture_handle)) {
    component.cached_texture = nullptr;
    component.cached_descriptor = nullptr;
    component.bound_handle = AssetHandle{};
  }

  ImGui::DragFloat2(PrefixLabel("Size").c_str(), &component.size.x, 1.0f,
                    1.0f, 4096.0f);

  ImGui::DragFloat(PrefixLabel("Min Size").c_str(), &component.min_size, 0.01f,
                   0.0f, 100.0f);

  ImGui::DragFloat(PrefixLabel("Max Size").c_str(), &component.max_size, 0.01f,
                   0.0f, 100.0f);

  ImGui::DragFloat2(PrefixLabel("Pivot").c_str(), &component.pivot.x, 0.01f,
                    0.0f, 1.0f);

  ImGui::ColorEdit4(PrefixLabel("Tint").c_str(), &component.tint.r);

  ImGui::InputInt(PrefixLabel("Sort Layer").c_str(), &component.sort_layer);

  const char* occlusion_names[] = {"Disabled", "Faded", "Always Visible"};
  int occlusion_idx = static_cast<int>(component.occlusion);
  if (ImGui::Combo(PrefixLabel("Occlusion").c_str(), &occlusion_idx,
                   occlusion_names, IM_ARRAYSIZE(occlusion_names))) {
    component.occlusion = static_cast<BillboardOcclusionMode>(occlusion_idx);
  }
  if (component.occlusion == BillboardOcclusionMode::Faded) {
    ImGui::DragFloat(PrefixLabel("Occluded Alpha").c_str(),
                     &component.occluded_alpha, 0.01f, 0.0f, 1.0f);
  }

  ImGui::TreePop();
}

void RenderAddComponentImGui_BillboardRendererComponent(Entity entity) {
  if (ImGui::MenuItem("Billboard Renderer") &&
      !entity.HasComponent<BillboardRendererComponent>()) {
    entity.AddComponent<BillboardRendererComponent>();
  }
}

static std::function<void(AssetHandle)> s_open_particle_effect;

void SetOpenParticleEffectCallback(std::function<void(AssetHandle)> callback) {
  s_open_particle_effect = std::move(callback);
}

void RenderComponentImGui(ParticleEmitterComponent& component, Entity entity) {
  bool visible = true;
  if (!editor::ui::section::ClosableTreeNode("Particle Emitter", &visible)) {
    if (!visible) {
      entity.RemoveComponent<ParticleEmitterComponent>();
      visible = true;
    }
    return;
  }

  AssetDropField("Effect", AssetType::ParticleEffect, component.effect);

  // Every setting of the effect itself lives in the asset.
  if (component.effect.IsValid()) {
    if (s_open_particle_effect &&
        ImGui::Button(ICON_LC_SPARKLES "  Edit Effect", ImVec2(-1, 0))) {
      s_open_particle_effect(component.effect);
    }
  } else {
    ImGui::TextDisabled("Drop a particle effect here.");
  }

  ImGui::Checkbox(PrefixLabel("Play On Start").c_str(),
                  &component.play_on_start);

  ImGui::DragFloat(PrefixLabel("Rate Scale").c_str(), &component.rate_scale,
                   0.01f, 0.0f, 100.0f);

  ImGui::ColorEdit4(PrefixLabel("Tint").c_str(), &component.tint.x);

  ImGui::TreePop();
}

void RenderAddComponentImGui_ParticleEmitterComponent(Entity entity) {
  if (ImGui::MenuItem("Particle Emitter") &&
      !entity.HasComponent<ParticleEmitterComponent>()) {
    entity.AddComponent<ParticleEmitterComponent>();
  }
}

void RenderComponentImGui(LineRendererComponent& component, Entity entity) {
  bool visible = true;
  if (!editor::ui::section::ClosableTreeNode("Line Renderer", &visible)) {
    if (!visible) {
      entity.RemoveComponent<LineRendererComponent>();
      visible = true;
    }
    return;
  }

  ImGui::Checkbox(PrefixLabel("Enabled").c_str(), &component.enabled);
  ImGui::Checkbox(PrefixLabel("World Space").c_str(), &component.world_space);
  ImGui::Checkbox(PrefixLabel("Loop").c_str(), &component.loop);
  ImGui::DragFloat(PrefixLabel("Width").c_str(), &component.width, 0.005f, 0.0f,
                   100.0f);
  ImGui::ColorEdit4(PrefixLabel("Tint").c_str(), &component.tint.x);
  AssetDropField("Texture", AssetType::Texture, component.texture);
  ImGui::DragFloat(PrefixLabel("Texture Tiling").c_str(),
                   &component.texture_tiling, 0.01f, 0.0f, 1000.0f);
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip(
        "World units per repeat of the texture. 0 stretches it once over "
        "the whole line.");
  }
  int blend = static_cast<int>(component.blend_mode);
  if (ImGui::Combo(PrefixLabel("Blend Mode").c_str(), &blend,
                   "Alpha\0Additive\0Premultiplied\0")) {
    component.blend_mode = static_cast<ParticleBlendMode>(blend);
  }
  ImGui::DragFloat(PrefixLabel("Glow").c_str(), &component.glow, 0.005f, 0.0f,
                   1.0f);
  if (ImGui::IsItemHovered()) {
    ImGui::SetTooltip(
        "Share of the color the line sends to bloom when bloom is "
        "Selective.");
  }

  float editor_width = ImGui::GetContentRegionAvail().x;
  ImGui::TextDisabled("Width over length");
  editor::CurveEditor("##line_width", component.width_over_length,
                      ImVec2(editor_width, 80.0f));
  ImGui::TextDisabled("Color over length");
  editor::GradientEditor("##line_color", component.color_over_length,
                         editor_width);

  if (ImGui::TreeNode("Points")) {
    int remove = -1;
    for (size_t i = 0; i < component.points.size(); i++) {
      ImGui::PushID(static_cast<int>(i));
      ImGui::SetNextItemWidth(-ImGui::GetFrameHeight() -
                              ImGui::GetStyle().ItemSpacing.x);
      ImGui::DragFloat3("##point", &component.points[i].x, 0.01f);
      ImGui::SameLine();
      if (ImGui::SmallButton("X")) {
        remove = static_cast<int>(i);
      }
      ImGui::PopID();
    }
    if (remove >= 0) {
      component.points.erase(component.points.begin() + remove);
    }
    if (ImGui::Button("Add Point")) {
      glm::vec3 next =
          component.points.empty()
              ? glm::vec3(0.0f)
              : component.points.back() + glm::vec3(0.0f, 0.0f, 1.0f);
      component.points.push_back(next);
    }
    ImGui::TreePop();
  }

  ImGui::TreePop();
}

void RenderAddComponentImGui_LineRendererComponent(Entity entity) {
  if (ImGui::MenuItem("Line Renderer") &&
      !entity.HasComponent<LineRendererComponent>()) {
    entity.AddComponent<LineRendererComponent>();
  }
}

void RenderComponentImGui(FogVolumeComponent& component, Entity entity) {
  bool visible = true;
  if (!editor::ui::section::ClosableTreeNode("Fog Volume", &visible)) {
    if (!visible) {
      entity.RemoveComponent<FogVolumeComponent>();
      visible = true;
    }
    return;
  }

  ImGui::Checkbox(PrefixLabel("Enabled").c_str(), &component.enabled);
  ImGui::DragFloat3(PrefixLabel("Size").c_str(), &component.size.x, 0.05f, 0.0f,
                    10000.0f);
  ImGui::ColorEdit3(PrefixLabel("Color").c_str(), &component.color.x);
  ImGui::DragFloat(PrefixLabel("Density").c_str(), &component.density, 0.005f,
                   0.0f, 10.0f);
  ImGui::DragFloat(PrefixLabel("Edge Softness").c_str(),
                   &component.edge_softness, 0.05f, 0.0f, 1000.0f);
  ImGui::SetItemTooltip("Meters from the sides inwards to its full density.");
  ImGui::TreePop();
}

void RenderAddComponentImGui_FogVolumeComponent(Entity entity) {
  if (ImGui::MenuItem("Fog Volume") &&
      !entity.HasComponent<FogVolumeComponent>()) {
    entity.AddComponent<FogVolumeComponent>();
  }
}

void RenderComponentImGui(BillboardTextComponent& component, Entity entity) {
  bool visible = true;
  if (!editor::ui::section::ClosableTreeNode("Billboard Text", &visible)) {
    if (!visible) {
      entity.RemoveComponent<BillboardTextComponent>();
      visible = true;
    }
    return;
  }

  AssetDropField("Font", AssetType::Font, component.font_handle);

  char buf[512];
  std::snprintf(buf, sizeof(buf), "%s", component.text.c_str());
  if (ImGui::InputText(PrefixLabel("Text").c_str(), buf, sizeof(buf))) {
    component.text = buf;
  }

  ImGui::DragFloat(PrefixLabel("Font Size").c_str(), &component.font_size, 0.5f,
                   1.0f, 512.0f);

  ImGui::ColorEdit4(PrefixLabel("Color").c_str(), &component.color.r);

  const char* alignment_names[] = {"Left", "Center", "Right"};
  int alignment_idx = static_cast<int>(component.alignment);
  if (ImGui::Combo(PrefixLabel("Alignment").c_str(), &alignment_idx,
                   alignment_names, IM_ARRAYSIZE(alignment_names))) {
    component.alignment = static_cast<TextAlignment>(alignment_idx);
  }

  ImGui::DragFloat(PrefixLabel("Min Size").c_str(), &component.min_size, 0.01f,
                   0.0f, 100.0f);
  ImGui::DragFloat(PrefixLabel("Max Size").c_str(), &component.max_size, 0.01f,
                   0.0f, 100.0f);
  ImGui::InputInt(PrefixLabel("Sort Layer").c_str(), &component.sort_layer);

  const char* occlusion_names[] = {"Disabled", "Faded", "Always Visible"};
  int occlusion_idx = static_cast<int>(component.occlusion);
  if (ImGui::Combo(PrefixLabel("Occlusion").c_str(), &occlusion_idx,
                   occlusion_names, IM_ARRAYSIZE(occlusion_names))) {
    component.occlusion = static_cast<BillboardOcclusionMode>(occlusion_idx);
  }
  if (component.occlusion == BillboardOcclusionMode::Faded) {
    ImGui::DragFloat(PrefixLabel("Occluded Alpha").c_str(),
                     &component.occluded_alpha, 0.01f, 0.0f, 1.0f);
  }

  ImGui::TreePop();
}

void RenderAddComponentImGui_BillboardTextComponent(Entity entity) {
  if (ImGui::MenuItem("Billboard Text") &&
      !entity.HasComponent<BillboardTextComponent>()) {
    entity.AddComponent<BillboardTextComponent>();
  }
}

void RenderComponentImGui(InteractableComponent& component, Entity entity) {
  bool visible = true;
  if (!editor::ui::section::ClosableTreeNode("Interactable", &visible)) {
    if (!visible) {
      entity.RemoveComponent<InteractableComponent>();
      visible = true;
    }
    return;
  }

  ImGui::Checkbox(PrefixLabel("Enabled").c_str(), &component.enabled);
  ImGui::Checkbox(PrefixLabel("Blocks Raycast").c_str(),
                  &component.blocks_raycast);

  if (component.hovered_) {
    ImGui::TextColored(ImVec4(0.4f, 1.0f, 0.4f, 1.0f), "Hovered");
  }
  if (component.pressed_) {
    ImGui::SameLine();
    ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.2f, 1.0f), "Pressed");
  }
  if (component.selected_) {
    ImGui::SameLine();
    ImGui::TextColored(ImVec4(0.4f, 0.6f, 1.0f, 1.0f), "Selected");
  }

  ImGui::TreePop();
}

void RenderAddComponentImGui_InteractableComponent(Entity entity) {
  if (ImGui::MenuItem("Interactable") &&
      !entity.HasComponent<InteractableComponent>()) {
    entity.AddComponent<InteractableComponent>();
  }
}

void RenderComponentImGui(NavigableComponent& component, Entity entity) {
  bool visible = true;
  if (!editor::ui::section::ClosableTreeNode("Navigable", &visible)) {
    if (!visible) {
      entity.RemoveComponent<NavigableComponent>();
      visible = true;
    }
    return;
  }

  auto nav_field = [&](const char* label, entt::entity& target) {
    Scene* scene = entity.GetScene();
    std::string name = "None (Auto)";
    if (target != entt::null && scene && scene->GetRegistry().valid(target)) {
      if (scene->HasComponent<TagComponent>(target)) {
        name = scene->GetComponent<TagComponent>(target).name;
      } else {
        name = "Entity";
      }
    }
    ImGui::Text("%s: %s", label, name.c_str());
    // Allow clearing with right-click
    if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
      target = entt::null;
    }
  };

  nav_field("Up", component.nav_up);
  nav_field("Down", component.nav_down);
  nav_field("Left", component.nav_left);
  nav_field("Right", component.nav_right);

  ImGui::TextDisabled("Right-click to clear (reset to auto)");

  ImGui::TreePop();
}

void RenderAddComponentImGui_NavigableComponent(Entity entity) {
  if (ImGui::MenuItem("Navigable") &&
      !entity.HasComponent<NavigableComponent>()) {
    entity.AddComponent<NavigableComponent>();
    if (!entity.HasComponent<InteractableComponent>()) {
      entity.AddComponent<InteractableComponent>();
    }
  }
}

void RenderComponentImGui(ReverbZoneComponent& component, Entity entity) {
  bool visible = true;
  if (!editor::ui::section::ClosableTreeNode("Reverb Zone", &visible)) {
    if (!visible) {
      entity.RemoveComponent<ReverbZoneComponent>();
      visible = true;
    }
    return;
  }

  ImGui::DragFloat(PrefixLabel("Radius").c_str(), &component.radius, 0.5f, 0.1f,
                   1000.0f);

  ImGui::DragFloat(PrefixLabel("Delay (ms)").c_str(), &component.delay_ms, 5.0f,
                   10.0f, 2000.0f);

  ImGui::SliderFloat(PrefixLabel("Decay").c_str(), &component.decay, 0.0f,
                     1.0f);

  ImGui::SliderFloat(PrefixLabel("Wet").c_str(), &component.wet, 0.0f, 1.0f);

  if (component.active_) {
    ImGui::TextColored(ImVec4(0.4f, 1.0f, 0.4f, 1.0f), "Active");
  }

  ImGui::TreePop();
}

void RenderAddComponentImGui_ReverbZoneComponent(Entity entity) {
  if (ImGui::MenuItem("Reverb Zone") &&
      !entity.HasComponent<ReverbZoneComponent>()) {
    entity.AddComponent<ReverbZoneComponent>();
  }
}

void RenderComponentImGui(NetworkIdentityComponent& component, Entity entity) {
  bool visible = true;
  if (!editor::ui::section::ClosableTreeNode("Network Identity", &visible)) {
    if (!visible) {
      entity.RemoveComponent<NetworkIdentityComponent>();
      visible = true;
    }
    return;
  }

  const char* authority_names[] = {"None", "Server", "Client"};
  int authority_idx = static_cast<int>(component.authority);
  ImGui::Text("Net ID: %u", component.net_id);
  ImGui::Text("Authority: %s",
              authority_names[std::min(authority_idx, 2)]);
  ImGui::Text("Owner Session: %lu", component.owner_session_id);
  ImGui::Text("Pending Spawn: %s", component.pending_spawn ? "Yes" : "No");

  ImGui::TreePop();
}

void RenderAddComponentImGui_NetworkIdentityComponent(Entity entity) {
  if (ImGui::MenuItem("Network Identity") &&
      !entity.HasComponent<NetworkIdentityComponent>()) {
    entity.AddComponent<NetworkIdentityComponent>();
  }
}

void InitializeEditorComponents() {
  ComponentUiRegistry::Register<IdComponent>("", "", nullptr, nullptr, nullptr);
  ComponentUiRegistry::Register<TagComponent>("", "", nullptr, nullptr, nullptr);
  ComponentUiRegistry::Register<TransformComponent>(
      "Transform", "", RenderComponentImGui, nullptr, nullptr,
      ICON_LC_BOX, 1);
  ComponentUiRegistry::Register<MeshRendererComponent>(
      "Mesh Renderer", "Rendering", RenderComponentImGui,
      RenderAddComponentImGui_MeshRendererComponent, nullptr,
      ICON_LC_BOX, 30);
  ComponentUiRegistry::Register<SkinnedMeshRendererComponent>(
      "Skinned Mesh Renderer", "Rendering", RenderComponentImGui,
      RenderAddComponentImGui_SkinnedMeshRendererComponent, nullptr,
      ICON_LC_BONE, 35);
  ComponentUiRegistry::Register<AnimatorComponent>(
      "Animator", "Rendering", RenderComponentImGui,
      RenderAddComponentImGui_AnimatorComponent, nullptr,
      ICON_LC_FILM, 20);
  ComponentUiRegistry::Register<BoneAttachmentComponent>(
      "Bone Attachment", "Rendering", RenderComponentImGui,
      RenderAddComponentImGui_BoneAttachmentComponent, nullptr,
      ICON_LC_PAPERCLIP, 21);
  ComponentUiRegistry::Register<CameraComponent>(
      "Camera", "Rendering", RenderComponentImGui,
      RenderAddComponentImGui_CameraComponent, nullptr,
      ICON_LC_CAMERA, 100);
  ComponentUiRegistry::Register<LightDirectComponent>(
      "Directional Light", "Lighting", RenderComponentImGui,
      RenderAddComponentImGui_LightDirectComponent, nullptr,
      ICON_LC_SUN, 80);
  ComponentUiRegistry::Register<LightPointComponent>(
      "Point Light", "Lighting", RenderComponentImGui,
      RenderAddComponentImGui_LightPointComponent, nullptr,
      ICON_LC_LIGHTBULB, 80);
  ComponentUiRegistry::Register<BehaviorsComponent>(
      "C# Script", "Scripting", RenderComponentImGui,
      RenderAddComponentImGui_BehaviorsComponent,
      RenderModalComponentImGui_BehaviorsComponent, ICON_LC_CODE, 25,
      /*frames_itself=*/true);
  ComponentUiRegistry::Register<BoxColliderComponent>(
      "Box Collider", "Physics", RenderComponentImGui,
      RenderAddComponentImGui_BoxColliderComponent, nullptr,
      ICON_LC_SQUARE_DASHED, 15);
  ComponentUiRegistry::Register<SphereColliderComponent>(
      "Sphere Collider", "Physics", RenderComponentImGui,
      RenderAddComponentImGui_SphereColliderComponent, nullptr,
      ICON_LC_CIRCLE, 15);
  ComponentUiRegistry::Register<CapsuleColliderComponent>(
      "Capsule Collider", "Physics", RenderComponentImGui,
      RenderAddComponentImGui_CapsuleColliderComponent, nullptr,
      ICON_LC_PILL, 15);
  ComponentUiRegistry::Register<MeshColliderComponent>(
      "Mesh Collider", "Physics", RenderComponentImGui,
      RenderAddComponentImGui_MeshColliderComponent, nullptr,
      ICON_LC_TRIANGLE, 15);
  ComponentUiRegistry::Register<RigidBodyComponent>(
      "Rigid Body", "Physics", RenderComponentImGui,
      RenderAddComponentImGui_RigidBodyComponent, nullptr,
      ICON_LC_WEIGHT, 40);
  ComponentUiRegistry::Register<CharacterControllerComponent>(
      "Character Controller", "Physics", RenderComponentImGui,
      RenderAddComponentImGui_CharacterControllerComponent, nullptr,
      ICON_LC_PERSON_STANDING, 42);
  ComponentUiRegistry::Register<ConstraintComponent>(
      "Constraint", "Physics", RenderComponentImGui,
      RenderAddComponentImGui_ConstraintComponent, nullptr,
      ICON_LC_LINK, 41);
  ComponentUiRegistry::Register<UIDocumentComponent>(
      "UI Document", "UI", RenderComponentImGui,
      RenderAddComponentImGui_UIDocumentComponent, nullptr,
      ICON_LC_FILE_TEXT, 45);
  ComponentUiRegistry::Register<RectangleTransformComponent>(
      "Rectangle Transform", "Canvas", RenderComponentImGui, nullptr, nullptr,
      ICON_LC_SQUARE, 5);
  ComponentUiRegistry::Register<CanvasComponent>(
      "Canvas", "Canvas", RenderComponentImGui,
      RenderAddComponentImGui_CanvasComponent, nullptr,
      ICON_LC_FRAME, 50);
  ComponentUiRegistry::Register<CanvasScalerComponent>(
      "Canvas Scaler", "Canvas", RenderComponentImGui,
      RenderAddComponentImGui_CanvasScalerComponent, nullptr,
      ICON_LC_RULER, 10);
  ComponentUiRegistry::Register<InteractableComponent>(
      "Interactable", "UI", RenderComponentImGui,
      RenderAddComponentImGui_InteractableComponent, nullptr,
      ICON_LC_HAND, 40);
  ComponentUiRegistry::Register<NavigableComponent>(
      "Navigable", "UI", RenderComponentImGui,
      RenderAddComponentImGui_NavigableComponent, nullptr,
      ICON_LC_NAVIGATION, 40);
  ComponentUiRegistry::Register<AudioSourceComponent>(
      "Audio Source", "Audio", RenderComponentImGui,
      RenderAddComponentImGui_AudioSourceComponent, nullptr,
      ICON_LC_VOLUME_2, 45);
  ComponentUiRegistry::Register<SpriteRendererComponent>(
      "Sprite Renderer", "Rendering", RenderComponentImGui,
      RenderAddComponentImGui_SpriteRendererComponent, nullptr,
      ICON_LC_IMAGE, 40);
  ComponentUiRegistry::Register<BillboardRendererComponent>(
      "Billboard Renderer", "Rendering", RenderComponentImGui,
      RenderAddComponentImGui_BillboardRendererComponent, nullptr,
      ICON_LC_IMAGE, 35);
  ComponentUiRegistry::Register<BillboardTextComponent>(
      "Billboard Text", "Rendering", RenderComponentImGui,
      RenderAddComponentImGui_BillboardTextComponent, nullptr,
      ICON_LC_TYPE, 35);
  ComponentUiRegistry::Register<ParticleEmitterComponent>(
      "Particle Emitter", "Rendering", RenderComponentImGui,
      RenderAddComponentImGui_ParticleEmitterComponent, nullptr,
      ICON_LC_SPARKLES, 35);
  ComponentUiRegistry::Register<LineRendererComponent>(
      "Line Renderer", "Rendering", RenderComponentImGui,
      RenderAddComponentImGui_LineRendererComponent, nullptr, ICON_LC_SPLINE,
      35);
  ComponentUiRegistry::Register<FogVolumeComponent>(
      "Fog Volume", "Rendering", RenderComponentImGui,
      RenderAddComponentImGui_FogVolumeComponent, nullptr, ICON_LC_CLOUD_FOG,
      35);
  ComponentUiRegistry::Register<ReverbZoneComponent>(
      "Reverb Zone", "Audio", RenderComponentImGui,
      RenderAddComponentImGui_ReverbZoneComponent, nullptr,
      ICON_LC_WAVES, 30);
  ComponentUiRegistry::Register<NetworkIdentityComponent>(
      "Network Identity", "Networking", RenderComponentImGui,
      RenderAddComponentImGui_NetworkIdentityComponent, nullptr,
      ICON_LC_NETWORK, 60);
}

void RenderExistingComponents(Entity entity) {
  namespace section = editor::ui::section;
  for (const auto& ti : RegistryOrder()) {
    const auto& desc = RegistryMap().at(ti);
    if (!desc.HasComponent(entity) || !desc.RenderSelf) {
      continue;
    }

    auto draw = [&] {
      ObserveComponent(entity, desc.type, [&] { desc.RenderSelf(entity); });
    };
    if (desc.frames_itself) {
      draw();
      continue;
    }
    section::DrawerSection(desc.icon.empty() ? nullptr : desc.icon.c_str(),
                           draw);
  }
}

std::string_view GetEntityIcon(Entity entity) {
  const ComponentDesc* best = nullptr;
  for (const auto& [ti, desc] : RegistryMap()) {
    if (desc.icon.empty()) {
      continue;
    }
    if (!desc.HasComponent(entity)) {
      continue;
    }
    if (!best || desc.icon_priority >= best->icon_priority) {
      best = &desc;
    }
  }
  return best ? std::string_view(best->icon) : std::string_view();
}

void RenderModals(Entity entity) {
  for (const std::type_index& ti : RegistryOrder()) {
    const ComponentDesc& desc = RegistryMap().at(ti);
    if (desc.RenderModal) {
      ObserveComponent(entity, desc.type, [&] { desc.RenderModal(entity); });
    }
  }
}

void RenderAddPopup(Entity entity) {
  static char search_buf[128] = "";

  ImGui::SetNextItemWidth(-1);
  if (ImGui::IsWindowAppearing()) {
    ImGui::SetKeyboardFocusHere();
    search_buf[0] = '\0';
  }
  ImGui::InputTextWithHint("##component_search", "Search...", search_buf,
                           sizeof(search_buf));

  std::string filter(search_buf);
  // Lowercase for case-insensitive matching
  std::string filter_lower = filter;
  for (auto& c : filter_lower) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  }

  bool has_filter = !filter_lower.empty();

  // Collect groups in consistent order. Paired with Lucide icons that are
  // prepended to the BeginMenu label.
  struct GroupEntry {
    const char* name;
    const char* icon;
  };
  static const std::vector<GroupEntry> group_order = {
      {"Rendering",  ICON_LC_IMAGE},
      {"Lighting",   ICON_LC_SUN},
      {"Audio",      ICON_LC_VOLUME_2},
      {"Physics",    ICON_LC_WEIGHT},
      {"UI",         ICON_LC_HAND},
      {"Canvas",     ICON_LC_FRAME},
      {"Scripting",  ICON_LC_CODE},
      {"Networking", ICON_LC_NETWORK},
  };

  auto stage_icon = [](const ComponentDesc& desc) {
    ImGui::SetNextMenuItemIcon(desc.icon.empty() ? nullptr
                                                 : desc.icon.c_str());
  };

  if (has_filter) {
    // Flat filtered list (no groups)
    for (const auto& ti_o : RegistryOrder()) {
      const auto& desc = RegistryMap().at(ti_o);
      if (!desc.RenderAdd || desc.display_name.empty()) {
        continue;
      }
      std::string name_lower = desc.display_name;
      for (auto& c : name_lower) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
      }
      std::string group_lower = desc.group;
      for (auto& c : group_lower) {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
      }
      if (name_lower.find(filter_lower) != std::string::npos ||
          group_lower.find(filter_lower) != std::string::npos) {
        stage_icon(desc);
        ObserveComponent(entity, desc.type, [&] { desc.RenderAdd(entity); });
      }
    }
  } else {
    // Grouped view
    for (const auto& group : group_order) {
      bool has_items = false;
      for (const auto& ti_o : RegistryOrder()) {
        const auto& desc = RegistryMap().at(ti_o);
        if (desc.group == group.name && desc.RenderAdd) {
          has_items = true;
          break;
        }
      }
      if (!has_items) {
        continue;
      }

      std::string menu_label =
          std::string(group.icon) + "  " + group.name;
      if (ImGui::BeginMenu(menu_label.c_str())) {
        for (const auto& ti_o : RegistryOrder()) {
          const auto& desc = RegistryMap().at(ti_o);
          if (desc.group == group.name && desc.RenderAdd) {
            stage_icon(desc);
            ObserveComponent(entity, desc.type,
                             [&] { desc.RenderAdd(entity); });
          }
        }
        ImGui::EndMenu();
      }
    }
  }
}
void InitializeScriptFieldRenderers() {
  auto set_render = [](const char* type_name, ScriptFieldRenderFn fn) {
    auto* desc = ScriptFieldTypeRegistry::Find(type_name);
    if (desc) {
      desc->Render = std::move(fn);
    }
  };

  set_render("System.Int32",
      [](MonoObject* obj, MonoClassField* field, MonoProperty* prop,
         const std::string& label) -> bool {
        int32_t val = 0;
        mono_field_get_value(obj, field, &val);
        if (ImGui::DragInt(label.c_str(), &val, 1)) {
          if (prop) {
            void* args[1] = {&val};
            mono_property_set_value(prop, obj, args, nullptr);
          } else {
            mono_field_set_value(obj, field, &val);
          }
          return true;
        }
        return false;
      });

  set_render("System.Single",
      [](MonoObject* obj, MonoClassField* field, MonoProperty* prop,
         const std::string& label) -> bool {
        float val = 0.0f;
        mono_field_get_value(obj, field, &val);
        if (ImGui::DragFloat(label.c_str(), &val, 0.1f)) {
          if (prop) {
            void* args[1] = {&val};
            mono_property_set_value(prop, obj, args, nullptr);
          } else {
            mono_field_set_value(obj, field, &val);
          }
          return true;
        }
        return false;
      });

  set_render("System.Boolean",
      [](MonoObject* obj, MonoClassField* field, MonoProperty* prop,
         const std::string& label) -> bool {
        MonoBoolean val = 0;
        mono_field_get_value(obj, field, &val);
        bool b = val != 0;
        if (ImGui::Checkbox(label.c_str(), &b)) {
          MonoBoolean mb = b ? 1 : 0;
          if (prop) {
            void* args[1] = {&mb};
            mono_property_set_value(prop, obj, args, nullptr);
          } else {
            mono_field_set_value(obj, field, &mb);
          }
          return true;
        }
        return false;
      });

  set_render("System.String",
      [](MonoObject* obj, MonoClassField* field, MonoProperty* prop,
         const std::string& label) -> bool {
        MonoString* mono_str = nullptr;
        mono_field_get_value(obj, field, &mono_str);
        std::string str;
        if (mono_str) {
          char* cstr = mono_string_to_utf8(mono_str);
          str = cstr;
          mono_free(cstr);
        }
        if (ImGui::InputText(label.c_str(), &str)) {
          MonoString* new_val = mono_string_new(
              Engine::script_manager().app_domain(), str.c_str());
          if (prop) {
            void* args[1] = {new_val};
            mono_property_set_value(prop, obj, args, nullptr);
          } else {
            mono_field_set_value(obj, field, new_val);
          }
          return true;
        }
        return false;
      });

  // Entity reference
  set_render("WieselEngine.Entity",
      [](MonoObject* obj, MonoClassField* field, MonoProperty* prop,
         const std::string& label) -> bool {
        MonoObject* entity_obj = nullptr;
        mono_field_get_value(obj, field, &entity_obj);
        std::string entity_label = "(None)";
        entt::entity current_entity_id = entt::null;

        if (entity_obj) {
          MonoClassField* id_field = mono_class_get_field_from_name(
              Engine::script_manager().entity_class(), "entityId");
          if (id_field) {
            uint64_t id_val = 0;
            mono_field_get_value(entity_obj, id_field, &id_val);
            current_entity_id = static_cast<entt::entity>(id_val);
          }
        }

        ImGui::InputText(label.c_str(), &entity_label,
                         ImGuiInputTextFlags_ReadOnly);

        if (ImGui::BeginDragDropTarget()) {
          if (const ImGuiPayload* payload =
                  ImGui::AcceptDragDropPayload("SceneHierarchy Entity")) {
            auto* ref = static_cast<const EntityRef*>(payload->Data);
            Entity resolved = ref->Resolve();
            if (resolved) {
              MonoObject* new_entity =
                  mono_object_new(Engine::script_manager().app_domain(),
                                  Engine::script_manager().entity_class());
              MonoMethod* ctor = mono_class_get_method_from_name(
                  Engine::script_manager().entity_class(), ".ctor", 2);
              uint64_t scene_ptr =
                  reinterpret_cast<uint64_t>(resolved.GetScene());
              uint64_t entity_id = static_cast<uint64_t>(resolved.handle());
              void* args[2] = {&scene_ptr, &entity_id};
              mono_runtime_invoke(ctor, new_entity, args, nullptr);
              mono_field_set_value(obj, field, new_entity);
            }
          }
          ImGui::EndDragDropTarget();
        }

        if (current_entity_id != entt::null) {
          ImGui::SameLine();
          std::string clear_id = "X##clear_" + label;
          if (ImGui::SmallButton(clear_id.c_str())) {
            MonoObject* null_val = nullptr;
            mono_field_set_value(obj, field, &null_val);
            return true;
          }
        }
        return false;
      });

  // Prefab
  set_render("WieselEngine.Prefab",
      [](MonoObject* obj, MonoClassField* field, MonoProperty* prop,
         const std::string& label) -> bool {
        MonoObject* prefab_obj = nullptr;
        mono_field_get_value(obj, field, &prefab_obj);
        std::string prefab_label = "(None)";

        if (prefab_obj) {
          MonoClassField* handle_field = mono_class_get_field_from_name(
              Engine::script_manager().prefab_class(), "handle");
          if (handle_field) {
            MonoString* handle_str = nullptr;
            mono_field_get_value(prefab_obj, handle_field, &handle_str);
            if (handle_str) {
              const char* cstr = mono_string_to_utf8(handle_str);
              if (cstr && cstr[0]) {
                AssetHandle h = AssetHandle::FromString(cstr);
                const AssetMetadata* meta =
                    Engine::asset_manager().GetMetadata(h);
                if (meta) {
                  prefab_label =
                      VirtualFileSystem::Stem(meta->virtual_source_path);
                } else {
                  prefab_label = cstr;
                }
              }
              mono_free((void*)cstr);
            }
          }
        }

        ImGui::InputText(label.c_str(), &prefab_label,
                         ImGuiInputTextFlags_ReadOnly);

        bool changed = false;
        if (ImGui::BeginDragDropTarget()) {
          AssetHandle dropped_handle;

          if (const ImGuiPayload* payload =
                  ImGui::AcceptDragDropPayload("AssetHandle")) {
            AssetHandle dropped =
                *static_cast<const AssetHandle*>(payload->Data);
            const AssetMetadata* meta =
                Engine::asset_manager().GetMetadata(dropped);
            if (meta && meta->type == AssetType::Prefab) {
              dropped_handle = dropped;
            }
          } else if (const ImGuiPayload* payload =
                         ImGui::AcceptDragDropPayload("BrowserFile")) {
            std::string file_path(static_cast<const char*>(payload->Data));
            if (file_path.ends_with(".wprefab")) {
              auto physical_app = Engine::vfs()->GetPhysicalPath("app://");
              if (physical_app.has_value()) {
                std::filesystem::path rel =
                    std::filesystem::relative(file_path, *physical_app);
                std::string vfs_path = "app://" + rel.generic_string();
                dropped_handle =
                    Engine::asset_manager().FindBySourcePath(vfs_path);
              }
            }
          }

          if (dropped_handle.IsValid()) {
            MonoObject* new_prefab = prefab_obj;
            if (!new_prefab) {
              new_prefab =
                  mono_object_new(Engine::script_manager().app_domain(),
                                  Engine::script_manager().prefab_class());
              mono_runtime_object_init(new_prefab);
            }
            MonoClassField* handle_field = mono_class_get_field_from_name(
                Engine::script_manager().prefab_class(), "handle");
            if (handle_field) {
              std::string handle_str = dropped_handle.ToString();
              MonoString* mono_val = mono_string_new(
                  Engine::script_manager().app_domain(), handle_str.c_str());
              mono_field_set_value(new_prefab, handle_field, mono_val);
            }
            mono_field_set_value(obj, field, new_prefab);
            changed = true;
          }
          ImGui::EndDragDropTarget();
        }

        if (prefab_label != "(None)") {
          ImGui::SameLine();
          std::string clear_id = "X##clear_" + label;
          if (ImGui::SmallButton(clear_id.c_str())) {
            MonoObject* null_val = nullptr;
            mono_field_set_value(obj, field, &null_val);
            return true;
          }
        }
        return changed;
      });

  // AudioClip
  set_render("WieselEngine.AudioClip",
      [](MonoObject* obj, MonoClassField* field, MonoProperty* prop,
         const std::string& label) -> bool {
        MonoObject* clip_obj = nullptr;
        mono_field_get_value(obj, field, &clip_obj);
        std::string display = "(None)";
        std::string current_handle_str;

        if (clip_obj) {
          MonoClassField* handle_field = mono_class_get_field_from_name(
              mono_object_get_class(clip_obj), "handle");
          if (handle_field) {
            MonoString* h_str = nullptr;
            mono_field_get_value(clip_obj, handle_field, &h_str);
            if (h_str) {
              const char* cstr = mono_string_to_utf8(h_str);
              if (cstr && cstr[0]) {
                current_handle_str = cstr;
                AssetHandle h = AssetHandle::FromString(current_handle_str);
                const auto* meta = Engine::asset_manager().GetMetadata(h);
                if (meta) {
                  display = meta->name;
                }
              }
              mono_free((void*)cstr);
            }
          }
        }

        ImGui::InputText(label.c_str(), &display, ImGuiInputTextFlags_ReadOnly);

        bool changed = false;
        if (ImGui::BeginDragDropTarget()) {
          AssetHandle dropped_handle = AcceptAssetDragDrop(AssetType::Audio);
          if (dropped_handle.IsValid()) {
            MonoObject* new_clip = clip_obj;
            if (!new_clip) {
              new_clip = mono_object_new(
                  Engine::script_manager().app_domain(),
                  Engine::script_manager().audio_clip_class());
              mono_runtime_object_init(new_clip);
            }
            if (new_clip) {
              MonoClassField* handle_field = mono_class_get_field_from_name(
                  mono_object_get_class(new_clip), "handle");
              if (handle_field) {
                MonoString* h_val =
                    mono_string_new(Engine::script_manager().app_domain(),
                                    dropped_handle.ToString().c_str());
                mono_field_set_value(new_clip, handle_field, h_val);
              }
              mono_field_set_value(obj, field, new_clip);
              changed = true;
            }
          }
          ImGui::EndDragDropTarget();
        }

        if (!current_handle_str.empty()) {
          ImGui::SameLine();
          std::string clear_id = "X##clear_" + label;
          if (ImGui::SmallButton(clear_id.c_str())) {
            MonoObject* null_val = nullptr;
            mono_field_set_value(obj, field, &null_val);
            return true;
          }
        }
        return changed;
      });

  // Asset wrapper fields: a read-only name box that takes a dropped asset of
  // the right type, with a button to clear it.
  auto set_asset_render = [&set_render](const char* class_name,
                                        AssetType asset_type) {
    std::string mono_type = std::string("WieselEngine.") + class_name;
    set_render(mono_type.c_str(),
               [class_name, asset_type](MonoObject* obj, MonoClassField* field,
                                        MonoProperty* prop,
                                        const std::string& label) -> bool {
                 MonoObject* wrapper = nullptr;
                 mono_field_get_value(obj, field, &wrapper);
                 std::string current =
                     ScriptFieldTypeRegistry::GetAssetHandle(wrapper);
                 std::string display = "(None)";
                 if (!current.empty()) {
                   const auto* meta = Engine::asset_manager().GetMetadata(
                       AssetHandle::FromString(current));
                   if (meta) {
                     display = meta->name;
                   }
                 }
                 ImGui::InputText(label.c_str(), &display,
                                  ImGuiInputTextFlags_ReadOnly);

                 // A fresh wrapper each time, so a field the script left null works.
                 auto set_handle = [&](const std::string& handle) {
                   MonoObject* replacement =
                       ScriptFieldTypeRegistry::CreateAssetWrapper(class_name,
                                                                   handle);
                   if (!replacement) {
                     return false;
                   }
                   mono_field_set_value(obj, field, replacement);
                   return true;
                 };

                 bool changed = false;
                 if (ImGui::BeginDragDropTarget()) {
                   AssetHandle dropped = AcceptAssetDragDrop(asset_type);
                   if (dropped.IsValid()) {
                     changed = set_handle(dropped.ToString());
                   }
                   ImGui::EndDragDropTarget();
                 }
                 if (!current.empty()) {
                   ImGui::SameLine();
                   std::string clear_id = "X##clear_" + label;
                   if (ImGui::SmallButton(clear_id.c_str())) {
                     // An empty handle reads as "nothing assigned" in scripts.
                     return set_handle("");
                   }
                 }
                 return changed;
               });
  };
  set_asset_render("ParticleEffect", AssetType::ParticleEffect);
  set_asset_render("Model", AssetType::Model);
  set_asset_render("Material", AssetType::Material);
  set_asset_render("Skybox", AssetType::Skybox);
  set_asset_render("SceneAsset", AssetType::Scene);
  set_asset_render("TextAsset", AssetType::Text);

  set_render("WieselEngine.Font",
      [](MonoObject* obj, MonoClassField* field, MonoProperty* prop,
         const std::string& label) -> bool {
        MonoObject* font_obj = nullptr;
        mono_field_get_value(obj, field, &font_obj);
        std::string display = "(None)";
        std::string current_handle_str;

        if (font_obj) {
          MonoClassField* handle_field = mono_class_get_field_from_name(
              mono_object_get_class(font_obj), "handle");
          if (handle_field) {
            MonoString* h_str = nullptr;
            mono_field_get_value(font_obj, handle_field, &h_str);
            if (h_str) {
              const char* cstr = mono_string_to_utf8(h_str);
              if (cstr && cstr[0]) {
                current_handle_str = cstr;
                AssetHandle h = AssetHandle::FromString(current_handle_str);
                const auto* meta = Engine::asset_manager().GetMetadata(h);
                if (meta) {
                  display = meta->name;
                }
              }
              mono_free((void*)cstr);
            }
          }
        }

        ImGui::InputText(label.c_str(), &display, ImGuiInputTextFlags_ReadOnly);

        bool changed = false;
        if (ImGui::BeginDragDropTarget()) {
          AssetHandle dropped_handle = AcceptAssetDragDrop(AssetType::Font);
          if (dropped_handle.IsValid()) {
            MonoObject* new_font = font_obj;
            if (!new_font) {
              new_font = mono_object_new(
                  Engine::script_manager().app_domain(),
                  Engine::script_manager().font_class());
              mono_runtime_object_init(new_font);
            }
            if (new_font) {
              MonoClassField* handle_field = mono_class_get_field_from_name(
                  mono_object_get_class(new_font), "handle");
              if (handle_field) {
                MonoString* h_val =
                    mono_string_new(Engine::script_manager().app_domain(),
                                    dropped_handle.ToString().c_str());
                mono_field_set_value(new_font, handle_field, h_val);
              }
              mono_field_set_value(obj, field, new_font);
              changed = true;
            }
          }
          ImGui::EndDragDropTarget();
        }

        if (!current_handle_str.empty()) {
          ImGui::SameLine();
          std::string clear_id = "X##clear_" + label;
          if (ImGui::SmallButton(clear_id.c_str())) {
            MonoObject* null_val = nullptr;
            mono_field_set_value(obj, field, &null_val);
            return true;
          }
        }
        return changed;
      });
}

}  // namespace wiesel