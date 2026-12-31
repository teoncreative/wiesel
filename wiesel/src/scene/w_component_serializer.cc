//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

//
// Component serializer registry - single source of truth for component
// serialization used by both scene files and prefabs.
//
// JSON keys are stable API - do not rename without a version migration:
//   Transform, Camera, LightDirect, LightPoint, RigidBody, Constraint,
//   CharacterController,
//   BoxCollider,
//   SphereCollider, CapsuleCollider, MeshCollider, UIDocument, Behaviors,
//   RectangleTransform, Canvas, CanvasScaler,
//   AudioSource, ReverbZone, Interactable,
//   Navigable, SpriteRenderer, MeshRenderer, SkinnedMeshRenderer, Animator,
//   ParticleEmitter, LineRenderer, FogVolume
//

#include "scene/w_component_serializer.h"

#include "scene/w_component_registry.h"

#include "asset/w_asset_manager.h"
#include "audio/w_audio.h"
#include "behavior/w_behavior.h"
#include "behavior/w_native_behavior.h"
#include "mono_wrappers.h"
#include "networking/w_replication_types.h"
#include "particles/w_line_renderer.h"
#include "scene/w_fog.h"
#include "particles/w_particle_component.h"
#include "particles/w_particle_serializer.h"
#include "physics/w_character_controller.h"
#include "physics/w_collider.h"
#include "physics/w_constraint.h"
#include "physics/w_rigidbody.h"
#include "rendering/w_billboard_renderer.h"
#include "rendering/w_billboard_text.h"
#include "rendering/w_mesh.h"
#include "rendering/w_mesh_renderer.h"
#include "rendering/w_sprite.h"
#include "rendering/w_sprite_asset.h"
#include "scene/w_lights.h"
#include "script/mono/w_monobehavior.h"
#include "script/w_script_field_registry.h"
#include "ui/w_canvas.h"
#include "ui/w_interactable.h"
#include "ui/w_navigable.h"
#include "ui/w_ui_document.h"
#include "util/w_logger.h"
#include "w_engine.h"

namespace wiesel {

using json = nlohmann::json;

json SerializeUtil::Vec2(const glm::vec2& v) {
  return {v.x, v.y};
}

json SerializeUtil::Vec3(const glm::vec3& v) {
  return {v.x, v.y, v.z};
}

json SerializeUtil::Vec4(const glm::vec4& v) {
  return {v.x, v.y, v.z, v.w};
}

glm::vec2 SerializeUtil::Vec2(const json& v, glm::vec2 fallback) {
  if (!v.is_array() || v.size() < 2) {
    return fallback;
  }
  return {v[0].get<float>(), v[1].get<float>()};
}

glm::vec3 SerializeUtil::Vec3(const json& v, glm::vec3 fallback) {
  if (!v.is_array() || v.size() < 3) {
    return fallback;
  }
  return {v[0].get<float>(), v[1].get<float>(), v[2].get<float>()};
}

glm::vec4 SerializeUtil::Vec4(const json& v, glm::vec4 fallback) {
  if (!v.is_array() || v.size() < 4) {
    return fallback;
  }
  return {v[0].get<float>(), v[1].get<float>(), v[2].get<float>(),
          v[3].get<float>()};
}

void InitializeComponentSerializers() {
  // The name and tags are saved by the entity serializer, beside the uuid.
  // Registered so that whatever handles components by type, undo for one,
  // handles them the same way.
  ComponentRegistry::Register<TagComponent>(
      "Tag",
      [](TagComponent& tag, Entity& /*entity*/) -> json {
        return {{"name", tag.name}, {"tags", tag.tags}};
      },
      [](TagComponent& tag, const json& j, Entity& /*entity*/,
         Scene* /*scene*/) {
        tag.name = j.value("name", std::string("Entity"));
        tag.tags = j.value("tags", std::vector<std::string>());
      },
      ComponentOptions<TagComponent>{.always_present = true,
                                     .in_entity_header = true});

  ComponentRegistry::Register<TransformComponent>(
      "Transform",
      [](TransformComponent& t, Entity& /*entity*/) -> json {
        json transform;
        transform["position"] = SerializeUtil::Vec3(t.GetPosition());
        transform["rotation"] = SerializeUtil::Vec3(t.GetRotation());
        transform["scale"] = SerializeUtil::Vec3(t.GetScale());
        transform["pivot"] = SerializeUtil::Vec3(t.GetPivot());
        return transform;
      },
      [](TransformComponent& t, const json& j, Entity& /*entity*/,
         Scene* /*scene*/) {
        t.SetPosition(SerializeUtil::Vec3(j.value("position", json::array())));
        t.SetRotation(SerializeUtil::Vec3(j.value("rotation", json::array())));
        t.SetScale(
            SerializeUtil::Vec3(j.value("scale", json::array()), {1, 1, 1}));
        t.SetPivot(SerializeUtil::Vec3(j.value("pivot", json::array())));
      },
      ComponentOptions<TransformComponent>{.always_present = true});

  ComponentRegistry::Register<CameraComponent>(
      "Camera",
      [](CameraComponent& c, Entity& entity) -> json {
        json cam;
        cam["projection_mode"] = static_cast<int>(c.projection_mode);
        cam["field_of_view"] = c.field_of_view;
        cam["ortho_size"] = c.ortho_size;
        cam["background_color"] = {c.background_color.r, c.background_color.g,
                                   c.background_color.b, c.background_color.a};
        cam["near_plane"] = c.near_plane;
        cam["far_plane"] = c.far_plane;
        cam["viewport_size"] =
            SerializeUtil::Vec2(entity.GetScene()->GetGameViewSize());
        if (c.view != kWholeView) {
          cam["view"] = {c.view.x, c.view.y, c.view.z, c.view.w};
        }
        cam["enabled"] = c.enabled;
        return cam;
      },
      [](CameraComponent& c, const json& cj, Entity& entity,
         Scene* /*scene*/) {
        c.projection_mode =
            static_cast<ProjectionMode>(cj.value("projection_mode", 0));
        c.field_of_view = cj.value("field_of_view", 60.0f);
        c.ortho_size = cj.value("ortho_size", 5.0f);
        if (cj.contains("background_color") &&
            cj["background_color"].is_array() &&
            cj["background_color"].size() >= 4) {
          auto& bg = cj["background_color"];
          c.background_color = {bg[0], bg[1], bg[2], bg[3]};
        }
        c.near_plane = cj.value("near_plane", 0.01f);
        c.far_plane = cj.value("far_plane", 1000.0f);
        c.enabled = cj.value("enabled", true);
        c.view = kWholeView;
        if (cj.contains("view") && cj["view"].is_array() &&
            cj["view"].size() >= 4) {
          const json& view = cj["view"];
          c.view = {view[0], view[1], view[2], view[3]};
        }
        // The size of the whole game view, all there is to go by until a
        // window gives it another.
        const glm::vec2 view_size = SerializeUtil::Vec2(
            cj.value("viewport_size", json::array()), {1920, 1080});
        if (view_size.x > 0.0f && view_size.y > 0.0f) {
          entity.GetScene()->SetSavedViewSize(view_size);
        }
        c.Fit(entity.GetScene()->GetGameViewSize());
      });

  ComponentRegistry::Register<LightDirectComponent>(
      "LightDirect",
      [](LightDirectComponent& l, Entity& /*entity*/) -> json {
        json light;
        light["color"] = SerializeUtil::Vec3(l.light_data.base.color);
        light["ambient"] = l.light_data.base.ambient;
        light["diffuse"] = l.light_data.base.diffuse;
        light["specular"] = l.light_data.base.specular;
        light["density"] = l.light_data.base.density;
        light["shadow_softness"] = l.light_data.shadow_softness;
        light["cast_shadows"] = l.light_data.cast_shadows != 0;
        return light;
      },
      [](LightDirectComponent& l, const json& lj, Entity& /*entity*/,
         Scene* /*scene*/) {
        l.light_data.base.color =
            SerializeUtil::Vec3(lj.value("color", json::array()), {1, 1, 1});
        l.light_data.base.ambient = lj.value("ambient", 0.2f);
        l.light_data.base.diffuse = lj.value("diffuse", 1.0f);
        l.light_data.base.specular = lj.value("specular", 0.85f);
        l.light_data.base.density = lj.value("density", 1.0f);
        l.light_data.shadow_softness = lj.value("shadow_softness", 1.0f);
        l.light_data.cast_shadows = lj.value("cast_shadows", true) ? 1 : 0;
      });

  ComponentRegistry::Register<LightPointComponent>(
      "LightPoint",
      [](LightPointComponent& l, Entity& /*entity*/) -> json {
        json light;
        light["color"] = SerializeUtil::Vec3(l.light_data.base.color);
        light["ambient"] = l.light_data.base.ambient;
        light["diffuse"] = l.light_data.base.diffuse;
        light["specular"] = l.light_data.base.specular;
        light["density"] = l.light_data.base.density;
        light["constant"] = l.light_data.constant;
        light["linear"] = l.light_data.linear;
        light["exp"] = l.light_data.exp;
        light["range"] = l.light_data.range;
        light["cast_shadows"] = l.light_data.cast_shadows != 0;
        return light;
      },
      [](LightPointComponent& l, const json& lj, Entity& /*entity*/,
         Scene* /*scene*/) {
        l.light_data.base.color =
            SerializeUtil::Vec3(lj.value("color", json::array()), {1, 1, 1});
        l.light_data.base.ambient = lj.value("ambient", 0.2f);
        l.light_data.base.diffuse = lj.value("diffuse", 1.0f);
        l.light_data.base.specular = lj.value("specular", 0.85f);
        l.light_data.base.density = lj.value("density", 1.0f);
        l.light_data.constant = lj.value("constant", 1.0f);
        l.light_data.linear = lj.value("linear", 0.09f);
        l.light_data.exp = lj.value("exp", 0.032f);
        l.light_data.range = lj.value("range", 0.0f);
        l.light_data.cast_shadows = lj.value("cast_shadows", true) ? 1 : 0;
      });

  ComponentRegistry::Register<RigidBodyComponent>(
      "RigidBody",
      [](RigidBodyComponent& rb, Entity& /*entity*/) -> json {
        json body;
        body["type"] = static_cast<int>(rb.type);
        body["mass"] = rb.mass;
        body["friction"] = rb.friction;
        body["restitution"] = rb.restitution;
        body["linear_damping"] = rb.linear_damping;
        body["angular_damping"] = rb.angular_damping;
        body["motion_quality"] = static_cast<int>(rb.motion_quality);
        body["lock_position_x"] = rb.lock_position_x;
        body["lock_position_y"] = rb.lock_position_y;
        body["lock_position_z"] = rb.lock_position_z;
        body["lock_rotation_x"] = rb.lock_rotation_x;
        body["lock_rotation_y"] = rb.lock_rotation_y;
        body["lock_rotation_z"] = rb.lock_rotation_z;
        return body;
      },
      [](RigidBodyComponent& rb, const json& rbj, Entity& /*entity*/,
         Scene* /*scene*/) {
        rb.type = static_cast<RigidBodyType>(rbj.value("type", 0));
        rb.mass = rbj.value("mass", 1.0f);
        rb.friction = rbj.value("friction", 0.5f);
        rb.restitution = rbj.value("restitution", 0.0f);
        rb.linear_damping = rbj.value("linear_damping", 0.0f);
        rb.angular_damping = rbj.value("angular_damping", 0.05f);
        rb.motion_quality =
            static_cast<MotionQuality>(rbj.value("motion_quality", 0));
        rb.lock_position_x = rbj.value("lock_position_x", false);
        rb.lock_position_y = rbj.value("lock_position_y", false);
        rb.lock_position_z = rbj.value("lock_position_z", false);
        rb.lock_rotation_x = rbj.value("lock_rotation_x", false);
        rb.lock_rotation_y = rbj.value("lock_rotation_y", false);
        rb.lock_rotation_z = rbj.value("lock_rotation_z", false);
      });

  ComponentRegistry::Register<CharacterControllerComponent>(
      "CharacterController",
      [](CharacterControllerComponent& c, Entity& /*entity*/) -> json {
        json out;
        out["max_speed"] = c.max_speed;
        out["acceleration"] = c.acceleration;
        out["air_acceleration"] = c.air_acceleration;
        out["jump_speed"] = c.jump_speed;
        out["upright_stiffness"] = c.upright_stiffness;
        out["upright_damping"] = c.upright_damping;
        out["ground_check_distance"] = c.ground_check_distance;
        out["max_slope_degrees"] = c.max_slope_degrees;
        out["inherit_platform_velocity"] = c.inherit_platform_velocity;
        return out;
      },
      [](CharacterControllerComponent& c, const json& in, Entity& /*entity*/,
         Scene* /*scene*/) {
        c.max_speed = in.value("max_speed", 5.0f);
        c.acceleration = in.value("acceleration", 50.0f);
        c.air_acceleration = in.value("air_acceleration", 10.0f);
        c.jump_speed = in.value("jump_speed", 5.0f);
        c.upright_stiffness = in.value("upright_stiffness", 150.0f);
        c.upright_damping = in.value("upright_damping", 25.0f);
        c.ground_check_distance = in.value("ground_check_distance", 0.25f);
        c.max_slope_degrees = in.value("max_slope_degrees", 50.0f);
        c.inherit_platform_velocity =
            in.value("inherit_platform_velocity", true);
      });

  ComponentRegistry::Register<ConstraintComponent>(
      "Constraint",
      [](ConstraintComponent& c, Entity& /*entity*/) -> json {
        json out;
        out["type"] = static_cast<int>(c.type);
        out["target"] = c.target.ToString();
        out["anchor_a"] = SerializeUtil::Vec3(c.anchor_a);
        out["anchor_b"] = SerializeUtil::Vec3(c.anchor_b);
        out["min_distance"] = c.min_distance;
        out["max_distance"] = c.max_distance;
        out["axis"] = SerializeUtil::Vec3(c.axis);
        out["limit_min"] = c.limit_min;
        out["limit_max"] = c.limit_max;
        out["spring_frequency"] = c.spring_frequency;
        out["spring_damping"] = c.spring_damping;
        out["break_force"] = c.break_force;
        out["enabled"] = c.enabled;
        return out;
      },
      [](ConstraintComponent& c, const json& in, Entity& /*entity*/,
         Scene* /*scene*/) {
        c.type = static_cast<ConstraintType>(in.value("type", 1));
        if (in.contains("target")) {
          c.target =
              urkern::UUID::FromString(in.value("target", std::string{}));
        }
        c.anchor_a = SerializeUtil::Vec3(in.value("anchor_a", json::array()));
        c.anchor_b = SerializeUtil::Vec3(in.value("anchor_b", json::array()));
        c.min_distance = in.value("min_distance", -1.0f);
        c.max_distance = in.value("max_distance", -1.0f);
        c.axis = SerializeUtil::Vec3(in.value("axis", json::array()),
                                     {0.0f, 1.0f, 0.0f});
        if (glm::length(c.axis) < 0.0001f) {
          c.axis = glm::vec3(0.0f, 1.0f, 0.0f);
        }
        c.limit_min = in.value("limit_min", -180.0f);
        c.limit_max = in.value("limit_max", 180.0f);
        c.spring_frequency = in.value("spring_frequency", 0.0f);
        c.spring_damping = in.value("spring_damping", 0.0f);
        c.break_force = in.value("break_force", 0.0f);
        c.enabled = in.value("enabled", true);
        c.needs_rebuild = true;
      });

  ComponentRegistry::Register<BoxColliderComponent>(
      "BoxCollider",
      [](BoxColliderComponent& bc, Entity& /*entity*/) -> json {
        json collider;
        collider["offset"] = SerializeUtil::Vec3(bc.offset);
        collider["half_extents"] = SerializeUtil::Vec3(bc.half_extents);
        collider["is_trigger"] = bc.is_trigger;
        collider["is_one_way"] = bc.is_one_way;
        collider["collision_group"] = bc.collision_group;
        return collider;
      },
      [](BoxColliderComponent& bc, const json& bcj, Entity& /*entity*/,
         Scene* /*scene*/) {
        bc.offset = SerializeUtil::Vec3(bcj.value("offset", json::array()));
        bc.half_extents = SerializeUtil::Vec3(
            bcj.value("half_extents", json::array()), {0.5f, 0.5f, 0.5f});
        bc.is_trigger = bcj.value("is_trigger", false);
        bc.is_one_way = bcj.value("is_one_way", false);
        bc.collision_group = bcj.value("collision_group", 1);
      });

  ComponentRegistry::Register<SphereColliderComponent>(
      "SphereCollider",
      [](SphereColliderComponent& sc, Entity& /*entity*/) -> json {
        json collider;
        collider["offset"] = SerializeUtil::Vec3(sc.offset);
        collider["radius"] = sc.radius;
        collider["is_trigger"] = sc.is_trigger;
        collider["is_one_way"] = sc.is_one_way;
        collider["collision_group"] = sc.collision_group;
        return collider;
      },
      [](SphereColliderComponent& sc, const json& scj, Entity& /*entity*/,
         Scene* /*scene*/) {
        sc.offset = SerializeUtil::Vec3(scj.value("offset", json::array()));
        sc.radius = scj.value("radius", 0.5f);
        sc.is_trigger = scj.value("is_trigger", false);
        sc.is_one_way = scj.value("is_one_way", false);
        sc.collision_group = scj.value("collision_group", 1);
      });

  ComponentRegistry::Register<CapsuleColliderComponent>(
      "CapsuleCollider",
      [](CapsuleColliderComponent& cc, Entity& /*entity*/) -> json {
        json collider;
        collider["offset"] = SerializeUtil::Vec3(cc.offset);
        collider["radius"] = cc.radius;
        collider["height"] = cc.height;
        collider["axis"] = static_cast<int>(cc.axis);
        collider["is_trigger"] = cc.is_trigger;
        collider["is_one_way"] = cc.is_one_way;
        collider["collision_group"] = cc.collision_group;
        return collider;
      },
      [](CapsuleColliderComponent& cc, const json& ccj, Entity& /*entity*/,
         Scene* /*scene*/) {
        cc.offset = SerializeUtil::Vec3(ccj.value("offset", json::array()));
        cc.radius = ccj.value("radius", 0.3f);
        cc.height = ccj.value("height", 1.0f);
        cc.axis = static_cast<CapsuleAxis>(ccj.value("axis", 1));
        cc.is_trigger = ccj.value("is_trigger", false);
        cc.is_one_way = ccj.value("is_one_way", false);
        cc.collision_group = ccj.value("collision_group", 1);
      });

  ComponentRegistry::Register<MeshColliderComponent>(
      "MeshCollider",
      [](MeshColliderComponent& mc, Entity& /*entity*/) -> json {
        json collider;
        collider["offset"] = SerializeUtil::Vec3(mc.offset);
        collider["is_trigger"] = mc.is_trigger;
        collider["is_one_way"] = mc.is_one_way;
        collider["collision_group"] = mc.collision_group;
        if (mc.collider_handle.IsValid()) {
          collider["collider_handle"] = mc.collider_handle.ToString();
        }
        return collider;
      },
      [](MeshColliderComponent& mc, const json& mcj, Entity& /*entity*/,
         Scene* /*scene*/) {
        mc.offset = SerializeUtil::Vec3(mcj.value("offset", json::array()));
        mc.is_trigger = mcj.value("is_trigger", false);
        mc.is_one_way = mcj.value("is_one_way", false);
        mc.collision_group = mcj.value("collision_group", 1);
        if (mcj.contains("collider_handle")) {
          mc.collider_handle = AssetHandle::FromString(
              mcj["collider_handle"].get<std::string>());
        }
      });

  ComponentRegistry::Register<UIDocumentComponent>(
      "UIDocument",
      [](UIDocumentComponent& doc, Entity& /*entity*/) -> json {
        json j;
        j["document"] = doc.document_handle.ToString();
        j["visible"] = doc.visible;
        return j;
      },
      [](UIDocumentComponent& doc, const json& dj, Entity& /*entity*/,
         Scene* /*scene*/) {
        if (dj.contains("document") && dj["document"].is_string()) {
          doc.document_handle =
              AssetHandle::FromString(dj["document"].get<std::string>());
        }
        doc.visible = dj.value("visible", true);
      });

  ComponentRegistry::Register<BehaviorsComponent>(
      "Behaviors",
      [](BehaviorsComponent& bc, Entity& entity) -> json {
        Scene* scene = entity.GetScene();
        json scripts = json::array();
        for (auto& [name, behavior] : bc.behaviors_) {
          json script_json;
          script_json["name"] = name;

          // Serialize field values via the ScriptFieldTypeRegistry
          auto* mono_behavior = dynamic_cast<MonoBehavior*>(behavior.get());
          if (mono_behavior && mono_behavior->script_instance()) {
            ScriptInstance* instance = mono_behavior->script_instance();
            json fields_json;
            for (auto& [field_name, field_data] :
                 instance->script_data().fields()) {
              std::string type_name =
                  mono_type_get_name(mono_field_get_type(field_data.field()));
              nlohmann::json field_val;
              if (ScriptFieldTypeRegistry::SerializeField(
                      type_name, instance->handle(), field_data.field(),
                      field_val)) {
                if (!field_val.is_null()) {
                  fields_json[field_name] = field_val;
                }
              }
            }
            if (!fields_json.empty()) {
              script_json["fields"] = fields_json;
            }
          }

          scripts.push_back(script_json);
        }
        return scripts;
      },
      [](BehaviorsComponent& bc, const json& behaviors_json, Entity& entity,
         Scene* scene) {
        if (!behaviors_json.is_array()) {
          return;
        }
        for (const auto& script_entry : behaviors_json) {
          std::string script_name;
          json fields_json;

          if (script_entry.is_object()) {
            script_name = script_entry.value("name", "");
            if (script_entry.contains("fields")) {
              fields_json = script_entry["fields"];
            }
          }

          if (script_name.empty()) {
            continue;
          }

          // Check native behavior registry first, then fall back to C#
          // MonoBehavior
          auto& native_registry = Engine::behavior_registry();
          if (native_registry.Has(script_name)) {
            NativeBehavior* native =
                native_registry.Create(script_name, entity);
            if (native) {
              bc.behaviors_.insert_or_assign(
                  script_name, std::unique_ptr<IBehavior>(native));
            }
            continue;  // native behaviors don't have C# field serialization
          }

          auto& mono_behavior =
              bc.AddBehavior<MonoBehavior>(entity, script_name);
          if (!fields_json.empty()) {
            mono_behavior.SetPendingFields(fields_json);
          }
        }
      },
      // TOCHECK: rebuilding this component from its saved form, which is how
      // undo restores scripts and their fields, has not run: it needs the
      // script engine, which the tests do not start.
      ComponentOptions<BehaviorsComponent>{
          .before_remove = [](BehaviorsComponent& behaviors) {
            behaviors.End();
          }});

  ComponentRegistry::Register<RectangleTransformComponent>(
      "RectangleTransform",
      [](RectangleTransformComponent& rt, Entity& /*entity*/) -> json {
        json rtj;
        rtj["position"] = SerializeUtil::Vec2(rt.position);
        rtj["rotation"] = rt.rotation;
        rtj["size"] = SerializeUtil::Vec2(rt.size);
        rtj["scale"] = SerializeUtil::Vec2(rt.scale);
        rtj["anchor"] = static_cast<int>(rt.anchor);
        rtj["pivot"] = static_cast<int>(rt.pivot);
        rtj["size_mode_x"] = static_cast<int>(rt.size_mode_x);
        rtj["size_mode_y"] = static_cast<int>(rt.size_mode_y);
        rtj["padding"] = {rt.padding.x, rt.padding.y, rt.padding.z,
                          rt.padding.w};
        if (rt.margin.x != 0 || rt.margin.y != 0 || rt.margin.z != 0 ||
            rt.margin.w != 0) {
          rtj["margin"] = {rt.margin.x, rt.margin.y, rt.margin.z, rt.margin.w};
        }
        return rtj;
      },
      [](RectangleTransformComponent& rt, const json& rtj, Entity& /*entity*/,
         Scene* /*scene*/) {
        rt.position = SerializeUtil::Vec2(rtj.value("position", json::array()));
        rt.rotation = rtj.value("rotation", 0.0f);
        rt.size =
            SerializeUtil::Vec2(rtj.value("size", json::array()), {100, 100});
        rt.scale =
            SerializeUtil::Vec2(rtj.value("scale", json::array()), {1, 1});
        rt.anchor = static_cast<AnchorPreset>(rtj.value("anchor", 0));
        rt.pivot = static_cast<AnchorPreset>(rtj.value("pivot", 0));
        rt.size_mode_x = static_cast<SizeMode>(rtj.value("size_mode_x", 0));
        rt.size_mode_y = static_cast<SizeMode>(rtj.value("size_mode_y", 0));
        if (rtj.contains("padding") && rtj["padding"].is_array() &&
            rtj["padding"].size() >= 4) {
          rt.padding = {rtj["padding"][0], rtj["padding"][1], rtj["padding"][2],
                        rtj["padding"][3]};
        }
        if (rtj.contains("margin") && rtj["margin"].is_array() &&
            rtj["margin"].size() >= 4) {
          rt.margin = {rtj["margin"][0], rtj["margin"][1], rtj["margin"][2],
                       rtj["margin"][3]};
        }
      });

  ComponentRegistry::Register<CanvasComponent>(
      "Canvas",
      [](CanvasComponent& c, Entity& entity) -> json {
        json cj;
        cj["render_mode"] = static_cast<int>(c.render_mode);
        cj["direction"] = static_cast<int>(c.direction);
        cj["alignment"] = static_cast<int>(c.alignment);
        cj["spacing"] = c.spacing;
        cj["start_spacing"] = c.start_spacing;
        cj["end_spacing"] = c.end_spacing;
        cj["sort_order"] = c.sort_order;
        if (c.render_mode == CanvasRenderMode::ScreenSpaceCamera) {
          cj["plane_distance"] = c.plane_distance;
          // Serialize camera reference as urkern::UUID
          if (c.camera_entity != entt::null) {
            Scene* s = entity.GetScene();
            if (s && s->HasComponent<IdComponent>(c.camera_entity)) {
              cj["camera_uuid"] =
                  s->GetComponent<IdComponent>(c.camera_entity).Id.ToString();
            }
          }
        }
        if (c.player_index != 0) {
          cj["player_index"] = c.player_index;
        }
        return cj;
      },
      [](CanvasComponent& c, const json& cj, Entity& /*entity*/, Scene* scene) {
        c.render_mode =
            static_cast<CanvasRenderMode>(cj.value("render_mode", 0));
        c.direction = static_cast<LayoutDirection>(cj.value("direction", 0));
        c.alignment = static_cast<ChildAlignment>(cj.value("alignment", 0));
        c.spacing = cj.value("spacing", 0.0f);
        c.start_spacing = cj.value("start_spacing", 0.0f);
        c.end_spacing = cj.value("end_spacing", 0.0f);
        c.sort_order = cj.value("sort_order", 0);
        c.plane_distance = cj.value("plane_distance", 10.0f);
        if (cj.contains("camera_uuid") && cj["camera_uuid"].is_string() &&
            scene) {
          urkern::UUID cam_uuid =
              urkern::UUID::FromString(cj["camera_uuid"].get<std::string>());
          c.camera_entity = scene->FindEntityByUUID(cam_uuid);
        }
        c.player_index = cj.value("player_index", 0);
      });

  ComponentRegistry::Register<CanvasScalerComponent>(
      "CanvasScaler",
      [](CanvasScalerComponent& cs, Entity& /*entity*/) -> json {
        json csj;
        csj["scale_mode"] = static_cast<int>(cs.scale_mode);
        csj["reference_resolution"] = {cs.reference_resolution.x,
                                       cs.reference_resolution.y};
        csj["match_width_or_height"] = cs.match_width_or_height;
        csj["reference_pixels_per_unit"] = cs.reference_pixels_per_unit;
        return csj;
      },
      [](CanvasScalerComponent& cs, const json& csj, Entity& /*entity*/,
         Scene* /*scene*/) {
        cs.scale_mode = static_cast<ScaleMode>(csj.value("scale_mode", 0));
        if (csj.contains("reference_resolution") &&
            csj["reference_resolution"].is_array() &&
            csj["reference_resolution"].size() >= 2) {
          cs.reference_resolution = {csj["reference_resolution"][0],
                                     csj["reference_resolution"][1]};
        }
        cs.match_width_or_height = csj.value("match_width_or_height", 0.5f);
        cs.reference_pixels_per_unit =
            csj.value("reference_pixels_per_unit", 100.0f);
      });

  ComponentRegistry::Register<AudioSourceComponent>(
      "AudioSource",
      [](AudioSourceComponent& a, Entity& /*entity*/) -> json {
        json aj;
        if (a.clip.IsValid()) {
          aj["clip"] = a.clip.ToString();
        }
        aj["bus"] = static_cast<int>(a.bus);
        aj["volume"] = a.volume;
        aj["pitch"] = a.pitch;
        aj["loop"] = a.loop;
        aj["play_on_start"] = a.play_on_start;
        aj["mute"] = a.mute;
        aj["spatial_blend"] = a.spatial_blend;
        aj["min_distance"] = a.min_distance;
        aj["max_distance"] = a.max_distance;
        return aj;
      },
      [](AudioSourceComponent& a, const json& aj, Entity& /*entity*/,
         Scene* scene) {
        std::string clip_str = aj.value("clip", "");
        if (!clip_str.empty()) {
          a.clip = AssetHandle::FromString(clip_str);
          if (scene) {
            scene->RequestAsset(a.clip);
          }
        }
        a.bus = static_cast<AudioBus>(aj.value("bus", 1));
        a.volume = aj.value("volume", 1.0f);
        a.pitch = aj.value("pitch", 1.0f);
        a.loop = aj.value("loop", false);
        a.play_on_start = aj.value("play_on_start", false);
        a.mute = aj.value("mute", false);
        a.spatial_blend = aj.value("spatial_blend", 0.0f);
        a.min_distance = aj.value("min_distance", 1.0f);
        a.max_distance = aj.value("max_distance", 100.0f);
      });

  ComponentRegistry::Register<ReverbZoneComponent>(
      "ReverbZone",
      [](ReverbZoneComponent& r, Entity& /*entity*/) -> json {
        json rj;
        rj["radius"] = r.radius;
        rj["delay_ms"] = r.delay_ms;
        rj["decay"] = r.decay;
        rj["wet"] = r.wet;
        return rj;
      },
      [](ReverbZoneComponent& r, const json& rj, Entity& /*entity*/,
         Scene* /*scene*/) {
        r.radius = rj.value("radius", 10.0f);
        r.delay_ms = rj.value("delay_ms", 150.0f);
        r.decay = rj.value("decay", 0.4f);
        r.wet = rj.value("wet", 0.5f);
      });

  ComponentRegistry::Register<InteractableComponent>(
      "Interactable",
      [](InteractableComponent& ic, Entity& /*entity*/) -> json {
        json ij;
        ij["enabled"] = ic.enabled;
        ij["blocks_raycast"] = ic.blocks_raycast;
        return ij;
      },
      [](InteractableComponent& ic, const json& ij, Entity& /*entity*/,
         Scene* /*scene*/) {
        ic.enabled = ij.value("enabled", true);
        ic.blocks_raycast = ij.value("blocks_raycast", true);
      });

  ComponentRegistry::Register<NavigableComponent>(
      "Navigable",
      [](NavigableComponent& nav, Entity& entity) -> json {
        json nj;
        Scene* s = entity.GetScene();
        auto serialize_nav = [&](const std::string& key, entt::entity e) {
          if (e != entt::null && s && s->GetRegistry().valid(e) &&
              s->HasComponent<IdComponent>(e)) {
            nj[key] = s->GetComponent<IdComponent>(e).Id.ToString();
          }
        };
        serialize_nav("nav_up", nav.nav_up);
        serialize_nav("nav_down", nav.nav_down);
        serialize_nav("nav_left", nav.nav_left);
        serialize_nav("nav_right", nav.nav_right);
        return nj;
      },
      [](NavigableComponent& nav, const json& nj, Entity& entity,
         Scene* scene) {
        auto load_nav = [&](const std::string& key) -> entt::entity {
          if (nj.contains(key) && nj[key].is_string() && scene) {
            urkern::UUID uuid =
                urkern::UUID::FromString(nj[key].get<std::string>());
            entt::entity ent = scene->FindEntityByUUID(uuid);
            if (ent != entt::null) {
              return ent;
            }
          }
          return entt::null;
        };
        nav.nav_up = load_nav("nav_up");
        nav.nav_down = load_nav("nav_down");
        nav.nav_left = load_nav("nav_left");
        nav.nav_right = load_nav("nav_right");
      });

  ComponentRegistry::Register<SpriteRendererComponent>(
      "SpriteRenderer",
      [](SpriteRendererComponent& s, Entity& /*entity*/) -> json {
        json sj;
        if (s.sprite_handle_.IsValid()) {
          sj["sprite_handle"] = s.sprite_handle_.ToString();
        }
        sj["flip_x"] = s.flip_x_;
        sj["flip_y"] = s.flip_y_;
        sj["tint"] = {s.tint_.r, s.tint_.g, s.tint_.b, s.tint_.a};
        sj["sort_layer"] = s.sort_layer_;
        sj["pivot"] = {s.pivot_.x, s.pivot_.y};
        return sj;
      },
      [](SpriteRendererComponent& s, const json& sj, Entity& /*entity*/,
         Scene* scene) {
        std::string handle_str = sj.value("sprite_handle", "");
        if (!handle_str.empty()) {
          s.sprite_handle_ = AssetHandle::FromString(handle_str);
          if (scene) {
            scene->RequestAsset(s.sprite_handle_);
          }
          // Ensure the .wsprite (and its backing texture) is loaded
          if (s.sprite_handle_.IsValid()) {
            auto gpu =
                Engine::asset_manager().Get<SpriteGpuData>(s.sprite_handle_);
            if (!gpu) {
              Engine::asset_manager().LoadSync(s.sprite_handle_);
            }
          }
        }

        s.flip_x_ = sj.value("flip_x", false);
        s.flip_y_ = sj.value("flip_y", false);
        if (sj.contains("tint") && sj["tint"].is_array() &&
            sj["tint"].size() >= 4) {
          s.tint_ = {sj["tint"][0], sj["tint"][1], sj["tint"][2],
                     sj["tint"][3]};
        }
        s.sort_layer_ = sj.value("sort_layer", 0);
        if (sj.contains("pivot") && sj["pivot"].is_array() &&
            sj["pivot"].size() >= 2) {
          s.pivot_ = {sj["pivot"][0], sj["pivot"][1]};
        }
      });

  ComponentRegistry::Register<BillboardRendererComponent>(
      "BillboardRenderer",
      [](BillboardRendererComponent& b, Entity& /*entity*/) -> json {
        json bj;
        if (b.texture_handle.IsValid()) {
          bj["texture_handle"] = b.texture_handle.ToString();
        }
        bj["size"] = {b.size.x, b.size.y};
        bj["min_size"] = b.min_size;
        bj["max_size"] = b.max_size;
        bj["pivot"] = {b.pivot.x, b.pivot.y};
        bj["tint"] = {b.tint.r, b.tint.g, b.tint.b, b.tint.a};
        bj["sort_layer"] = b.sort_layer;
        bj["occlusion"] = static_cast<int>(b.occlusion);
        bj["occluded_alpha"] = b.occluded_alpha;
        return bj;
      },
      [](BillboardRendererComponent& b, const json& bj, Entity& /*entity*/,
         Scene* scene) {
        std::string handle_str = bj.value("texture_handle", "");
        if (!handle_str.empty()) {
          b.texture_handle = AssetHandle::FromString(handle_str);
          if (scene) {
            scene->RequestAsset(b.texture_handle);
          }
        }
        if (bj.contains("size") && bj["size"].is_array() &&
            bj["size"].size() >= 2) {
          b.size = {bj["size"][0], bj["size"][1]};
        }
        b.min_size = bj.value("min_size", 0.25f);
        b.max_size = bj.value("max_size", 4.0f);
        if (bj.contains("pivot") && bj["pivot"].is_array() &&
            bj["pivot"].size() >= 2) {
          b.pivot = {bj["pivot"][0], bj["pivot"][1]};
        }
        if (bj.contains("tint") && bj["tint"].is_array() &&
            bj["tint"].size() >= 4) {
          b.tint = {bj["tint"][0], bj["tint"][1], bj["tint"][2], bj["tint"][3]};
        }
        b.sort_layer = bj.value("sort_layer", 0);
        b.occlusion =
            static_cast<BillboardOcclusionMode>(bj.value("occlusion", 0));
        b.occluded_alpha = bj.value("occluded_alpha", 0.3f);
      });

  ComponentRegistry::Register<ParticleEmitterComponent>(
      "ParticleEmitter",
      [](ParticleEmitterComponent& p, Entity& /*entity*/) -> json {
        json pj;
        if (p.effect.IsValid()) {
          pj["effect"] = p.effect.ToString();
        }
        pj["play_on_start"] = p.play_on_start;
        pj["rate_scale"] = p.rate_scale;
        pj["tint"] = {p.tint.r, p.tint.g, p.tint.b, p.tint.a};
        return pj;
      },
      [](ParticleEmitterComponent& p, const json& pj, Entity& /*entity*/,
         Scene* scene) {
        std::string handle_str = pj.value("effect", "");
        if (!handle_str.empty()) {
          p.effect = AssetHandle::FromString(handle_str);
          if (scene) {
            scene->RequestAsset(p.effect);
          }
        }
        p.play_on_start = pj.value("play_on_start", true);
        p.rate_scale = pj.value("rate_scale", 1.0f);
        if (pj.contains("tint") && pj["tint"].is_array() &&
            pj["tint"].size() >= 4) {
          p.tint = {pj["tint"][0], pj["tint"][1], pj["tint"][2], pj["tint"][3]};
        }
      });

  ComponentRegistry::Register<LineRendererComponent>(
      "LineRenderer",
      [](LineRendererComponent& line, Entity& /*entity*/) -> json {
        json lj;
        lj["enabled"] = line.enabled;
        lj["world_space"] = line.world_space;
        lj["loop"] = line.loop;
        lj["width"] = line.width;
        lj["tint"] = {line.tint.r, line.tint.g, line.tint.b, line.tint.a};
        if (line.texture.IsValid()) {
          lj["texture"] = line.texture.ToString();
        }
        lj["texture_tiling"] = line.texture_tiling;
        lj["glow"] = line.glow;
        lj["blend_mode"] = static_cast<int>(line.blend_mode);
        lj["width_over_length"] =
            SerializeParticleCurve(line.width_over_length);
        lj["color_over_length"] =
            SerializeParticleGradient(line.color_over_length);
        json points = json::array();
        for (const glm::vec3& point : line.points) {
          points.push_back({point.x, point.y, point.z});
        }
        lj["points"] = points;
        return lj;
      },
      [](LineRendererComponent& line, const json& lj, Entity& /*entity*/,
         Scene* scene) {
        line.enabled = lj.value("enabled", true);
        line.world_space = lj.value("world_space", false);
        line.loop = lj.value("loop", false);
        line.width = lj.value("width", 0.1f);
        if (lj.contains("tint") && lj["tint"].is_array() &&
            lj["tint"].size() >= 4) {
          line.tint = {lj["tint"][0], lj["tint"][1], lj["tint"][2],
                       lj["tint"][3]};
        }
        line.texture = AssetHandle::FromString(lj.value("texture", ""));
        if (scene && line.texture.IsValid()) {
          scene->RequestAsset(line.texture);
        }
        line.texture_tiling = lj.value("texture_tiling", 0.0f);
        line.glow = lj.value("glow", 0.0f);
        line.blend_mode =
            static_cast<ParticleBlendMode>(lj.value("blend_mode", 0));
        DeserializeParticleCurve(lj, "width_over_length",
                                 line.width_over_length);
        DeserializeParticleGradient(lj, "color_over_length",
                                    line.color_over_length);
        if (lj.contains("points") && lj["points"].is_array()) {
          line.points.clear();
          for (const json& point : lj["points"]) {
            if (point.is_array() && point.size() >= 3) {
              line.points.push_back({point[0], point[1], point[2]});
            }
          }
        }
      });

  ComponentRegistry::Register<FogVolumeComponent>(
      "FogVolume",
      [](FogVolumeComponent& fog, Entity& /*entity*/) -> json {
        return {{"enabled", fog.enabled},
                {"size", SerializeUtil::Vec3(fog.size)},
                {"color", SerializeUtil::Vec3(fog.color)},
                {"density", fog.density},
                {"edge_softness", fog.edge_softness}};
      },
      [](FogVolumeComponent& fog, const json& fj, Entity& /*entity*/,
         Scene* /*scene*/) {
        fog.enabled = fj.value("enabled", true);
        fog.size = SerializeUtil::Vec3(fj.value("size", json()), fog.size);
        fog.color = SerializeUtil::Vec3(fj.value("color", json()), fog.color);
        fog.density = fj.value("density", fog.density);
        fog.edge_softness = fj.value("edge_softness", fog.edge_softness);
      });

  ComponentRegistry::Register<BillboardTextComponent>(
      "BillboardText",
      [](BillboardTextComponent& t, Entity& /*entity*/) -> json {
        json tj;
        if (t.font_handle.IsValid()) {
          tj["font_handle"] = t.font_handle.ToString();
        }
        tj["text"] = t.text;
        tj["font_size"] = t.font_size;
        tj["color"] = {t.color.r, t.color.g, t.color.b, t.color.a};
        tj["alignment"] = static_cast<int>(t.alignment);
        tj["min_size"] = t.min_size;
        tj["max_size"] = t.max_size;
        tj["sort_layer"] = t.sort_layer;
        tj["occlusion"] = static_cast<int>(t.occlusion);
        tj["occluded_alpha"] = t.occluded_alpha;
        return tj;
      },
      [](BillboardTextComponent& t, const json& tj, Entity& /*entity*/,
         Scene* scene) {
        std::string handle_str = tj.value("font_handle", "");
        if (!handle_str.empty()) {
          t.font_handle = AssetHandle::FromString(handle_str);
          if (scene) {
            scene->RequestAsset(t.font_handle);
          }
        }
        t.text = tj.value("text", "");
        t.font_size = tj.value("font_size", 32.0f);
        if (tj.contains("color") && tj["color"].is_array() &&
            tj["color"].size() >= 4) {
          t.color = {tj["color"][0], tj["color"][1], tj["color"][2],
                     tj["color"][3]};
        }
        t.alignment = static_cast<TextAlignment>(tj.value("alignment", 1));
        t.min_size = tj.value("min_size", 0.25f);
        t.max_size = tj.value("max_size", 4.0f);
        t.sort_layer = tj.value("sort_layer", 0);
        t.occlusion =
            static_cast<BillboardOcclusionMode>(tj.value("occlusion", 0));
        t.occluded_alpha = tj.value("occluded_alpha", 0.3f);
      });

  // MeshRendererComponent
  ComponentRegistry::Register<MeshRendererComponent>(
      "MeshRenderer",
      [](MeshRendererComponent& mr, Entity& /*entity*/) -> json {
        json j;
        if (mr.model_handle.IsValid()) {
          j["model_handle"] = mr.model_handle.ToString();
        }
        j["mesh_index"] = mr.mesh_index;
        j["enable_rendering"] = mr.enable_rendering;
        j["receive_shadows"] = mr.receive_shadows;
        if (mr.material_handle.IsValid()) {
          j["material_handle"] = mr.material_handle.ToString();
        }
        return j;
      },
      [](MeshRendererComponent& mr, const json& j, Entity& /*entity*/,
         Scene* scene) {
        std::string model_str = j.value("model_handle", "");
        if (!model_str.empty()) {
          mr.model_handle = AssetHandle::FromString(model_str);
          if (scene) {
            scene->RequestAsset(mr.model_handle);
          }
        }
        mr.mesh_index = j.value("mesh_index", -1);
        mr.enable_rendering = j.value("enable_rendering", true);
        mr.receive_shadows = j.value("receive_shadows", true);
        std::string mat_str = j.value("material_handle", "");
        if (!mat_str.empty()) {
          mr.material_handle = AssetHandle::FromString(mat_str);
        }
      });

  // SkinnedMeshRendererComponent
  ComponentRegistry::Register<SkinnedMeshRendererComponent>(
      "SkinnedMeshRenderer",
      [](SkinnedMeshRendererComponent& mr, Entity& entity) -> json {
        json j;
        if (mr.model_handle.IsValid()) {
          j["model_handle"] = mr.model_handle.ToString();
        }
        j["mesh_index"] = mr.mesh_index;
        j["enable_rendering"] = mr.enable_rendering;
        j["receive_shadows"] = mr.receive_shadows;
        if (mr.material_handle.IsValid()) {
          j["material_handle"] = mr.material_handle.ToString();
        }
        // Save skeleton root's urkern::UUID for resolution on load
        if (mr.skeleton_root != entt::null) {
          Scene* scene = entity.GetScene();
          if (scene && scene->HasEntity(mr.skeleton_root) &&
              scene->HasComponent<IdComponent>(mr.skeleton_root)) {
            j["skeleton_root_uuid"] =
                scene->GetComponent<IdComponent>(mr.skeleton_root)
                    .Id.ToString();
          }
        }
        return j;
      },
      [](SkinnedMeshRendererComponent& mr, const json& j, Entity& entity,
         Scene* scene) {
        std::string model_str = j.value("model_handle", "");
        if (!model_str.empty()) {
          mr.model_handle = AssetHandle::FromString(model_str);
          if (scene) {
            scene->RequestAsset(mr.model_handle);
          }
        }
        mr.mesh_index = j.value("mesh_index", -1);
        mr.enable_rendering = j.value("enable_rendering", true);
        mr.receive_shadows = j.value("receive_shadows", true);
        std::string mat_str = j.value("material_handle", "");
        if (!mat_str.empty()) {
          mr.material_handle = AssetHandle::FromString(mat_str);
        }
        // Resolve skeleton root from saved urkern::UUID
        std::string root_uuid_str = j.value("skeleton_root_uuid", "");
        if (!root_uuid_str.empty() && scene) {
          urkern::UUID root_uuid = urkern::UUID::FromString(root_uuid_str);
          entt::entity root_entity = scene->FindEntityByUUID(root_uuid);
          if (root_entity != entt::null) {
            mr.skeleton_root = root_entity;
          } else {
            LOG_WARN("SkinnedMeshRenderer: could not resolve skeleton_root {}",
                     root_uuid_str);
          }
        }
      });

  // Unified Animator serializer
  ComponentRegistry::Register<AnimatorComponent>(
      "Animator",
      [](AnimatorComponent& a, Entity& /*entity*/) -> json {
        json aj;
        if (a.controller_handle.IsValid()) {
          aj["controller_handle"] = a.controller_handle.ToString();
        }
        aj["playing"] = a.playing;
        aj["playback_speed"] = a.playback_speed;
        return aj;
      },
      [](AnimatorComponent& a, const json& aj, Entity& /*entity*/,
         Scene* scene) {
        std::string handle_str = aj.value("controller_handle", "");
        if (!handle_str.empty()) {
          a.controller_handle = AssetHandle::FromString(handle_str);
          if (scene) {
            scene->RequestAsset(a.controller_handle);
          }
          if (a.controller_handle.IsValid()) {
            Engine::asset_manager().LoadSync(a.controller_handle);
          }
        }
        a.playing = aj.value("playing", true);
        a.playback_speed = aj.value("playback_speed", 1.0f);
      });

  ComponentRegistry::Register<BoneAttachmentComponent>(
      "BoneAttachment",
      [](BoneAttachmentComponent& attachment, Entity& /*entity*/) -> json {
        return {{"bone", attachment.bone}};
      },
      [](BoneAttachmentComponent& attachment, const json& saved,
         Entity& /*entity*/, Scene* /*scene*/) {
        attachment.bone = saved.value("bone", "");
      });

  ComponentRegistry::Register<NetworkIdentityComponent>(
      "NetworkIdentity",
      [](NetworkIdentityComponent& n, Entity& /*entity*/) -> json {
        json nj;
        nj["authority"] = static_cast<int>(n.authority);
        return nj;
      },
      [](NetworkIdentityComponent& n, const json& nj, Entity& /*entity*/,
         Scene* /*scene*/) {
        n.authority = static_cast<NetworkAuthority>(nj.value("authority", 1));
      });
}

}  // namespace wiesel
