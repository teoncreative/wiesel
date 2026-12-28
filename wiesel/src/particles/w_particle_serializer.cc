//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "particles/w_particle_serializer.h"

#include <nlohmann/json.hpp>
#include <string>
#include <type_traits>

namespace wiesel {

namespace {

using json = nlohmann::json;

constexpr int kParticleFormatVersion = 1;

json ToJson(const glm::vec3& v) {
  return {v.x, v.y, v.z};
}

json ToJson(const glm::vec4& v) {
  return {v.x, v.y, v.z, v.w};
}

json ToJson(const AssetHandle& handle) {
  return handle.IsValid() ? handle.ToString() : std::string();
}

json ToJson(const ParticleCurve& curve) {
  json keys = json::array();
  for (const ParticleCurveKey& key : curve.keys()) {
    keys.push_back({key.time, key.value});
  }
  return {{"interp", static_cast<int>(curve.interp())}, {"keys", keys}};
}

json ToJson(const ParticleGradient& gradient) {
  json keys = json::array();
  for (const ParticleGradientKey& key : gradient.keys()) {
    keys.push_back({{"t", key.time}, {"c", ToJson(key.color)}});
  }
  return keys;
}

// Curves are written only for the modes that read them.
json ToJson(const ParticleValue& value) {
  json j;
  j["mode"] = static_cast<int>(value.mode);
  j["constant"] = value.constant;
  j["constant_min"] = value.constant_min;
  if (value.mode == ParticleValueMode::Curve ||
      value.mode == ParticleValueMode::CurveRange) {
    j["multiplier"] = value.multiplier;
    j["curve"] = ToJson(value.curve);
  }
  if (value.mode == ParticleValueMode::CurveRange) {
    j["curve_min"] = ToJson(value.curve_min);
  }
  return j;
}

json ToJson(const ParticleColor& color) {
  json j;
  j["mode"] = static_cast<int>(color.mode);
  j["color"] = ToJson(color.color);
  j["color_min"] = ToJson(color.color_min);
  if (color.mode == ParticleColorMode::Gradient ||
      color.mode == ParticleColorMode::GradientRange) {
    j["gradient"] = ToJson(color.gradient);
  }
  if (color.mode == ParticleColorMode::GradientRange) {
    j["gradient_min"] = ToJson(color.gradient_min);
  }
  return j;
}

void Read(const json& j, const char* key, bool& out) {
  auto it = j.find(key);
  if (it != j.end() && it->is_boolean()) {
    out = it->get<bool>();
  }
}

void Read(const json& j, const char* key, float& out) {
  auto it = j.find(key);
  if (it != j.end() && it->is_number()) {
    out = it->get<float>();
  }
}

void Read(const json& j, const char* key, int32_t& out) {
  auto it = j.find(key);
  if (it != j.end() && it->is_number()) {
    out = it->get<int32_t>();
  }
}

void Read(const json& j, const char* key, uint32_t& out) {
  auto it = j.find(key);
  if (it != j.end() && it->is_number()) {
    out = it->get<uint32_t>();
  }
}

void Read(const json& j, const char* key, uint16_t& out) {
  auto it = j.find(key);
  if (it != j.end() && it->is_number()) {
    out = it->get<uint16_t>();
  }
}

template <typename Enum>
requires std::is_enum_v<Enum> void Read(const json& j, const char* key,
                                        Enum& out) {
  auto it = j.find(key);
  if (it != j.end() && it->is_number_integer()) {
    out = static_cast<Enum>(it->get<int>());
  }
}

bool ReadVec(const json& value, float* out, size_t count) {
  if (!value.is_array() || value.size() < count) {
    return false;
  }
  for (size_t i = 0; i < count; i++) {
    if (!value[i].is_number()) {
      return false;
    }
  }
  for (size_t i = 0; i < count; i++) {
    out[i] = value[i].get<float>();
  }
  return true;
}

void Read(const json& j, const char* key, glm::vec3& out) {
  auto it = j.find(key);
  if (it != j.end()) {
    ReadVec(*it, &out.x, 3);
  }
}

void Read(const json& j, const char* key, glm::vec4& out) {
  auto it = j.find(key);
  if (it != j.end()) {
    ReadVec(*it, &out.x, 4);
  }
}

void Read(const json& j, const char* key, AssetHandle& out) {
  auto it = j.find(key);
  if (it != j.end() && it->is_string()) {
    std::string text = it->get<std::string>();
    out = text.empty() ? AssetHandle() : AssetHandle::FromString(text);
  }
}

void Read(const json& j, const char* key, ParticleCurve& out) {
  auto it = j.find(key);
  if (it == j.end() || !it->is_object()) {
    return;
  }
  ParticleCurveInterp interp = out.interp();
  Read(*it, "interp", interp);
  std::vector<ParticleCurveKey> keys;
  auto keys_it = it->find("keys");
  if (keys_it != it->end() && keys_it->is_array()) {
    for (const json& entry : *keys_it) {
      float pair[2] = {0.0f, 0.0f};
      if (ReadVec(entry, pair, 2)) {
        keys.push_back({pair[0], pair[1]});
      }
    }
  }
  out.Set(std::move(keys), interp);
}

void Read(const json& j, const char* key, ParticleGradient& out) {
  auto it = j.find(key);
  if (it == j.end() || !it->is_array()) {
    return;
  }
  std::vector<ParticleGradientKey> keys;
  for (const json& entry : *it) {
    if (!entry.is_object()) {
      continue;
    }
    ParticleGradientKey gradient_key;
    Read(entry, "t", gradient_key.time);
    Read(entry, "c", gradient_key.color);
    keys.push_back(gradient_key);
  }
  out.Set(std::move(keys));
}

void Read(const json& j, const char* key, ParticleValue& out) {
  auto it = j.find(key);
  if (it == j.end() || !it->is_object()) {
    return;
  }
  Read(*it, "mode", out.mode);
  Read(*it, "constant", out.constant);
  Read(*it, "constant_min", out.constant_min);
  Read(*it, "multiplier", out.multiplier);
  Read(*it, "curve", out.curve);
  Read(*it, "curve_min", out.curve_min);
}

void Read(const json& j, const char* key, ParticleColor& out) {
  auto it = j.find(key);
  if (it == j.end() || !it->is_object()) {
    return;
  }
  Read(*it, "mode", out.mode);
  Read(*it, "color", out.color);
  Read(*it, "color_min", out.color_min);
  Read(*it, "gradient", out.gradient);
  Read(*it, "gradient_min", out.gradient_min);
}

// The object under `key`, or an empty one so every Read falls through to
// its default.
const json& Section(const json& j, const char* key) {
  static const json empty = json::object();
  auto it = j.find(key);
  if (it != j.end() && it->is_object()) {
    return *it;
  }
  return empty;
}

}  // namespace

json SerializeParticleEffect(const ParticleEffectData& effect) {
  json j;
  j["version"] = kParticleFormatVersion;

  const ParticleMainModule& main = effect.main;
  j["main"] = {
      {"duration", main.duration},
      {"looping", main.looping},
      {"prewarm", main.prewarm},
      {"start_delay", main.start_delay},
      {"start_lifetime", ToJson(main.start_lifetime)},
      {"start_speed", ToJson(main.start_speed)},
      {"start_size", ToJson(main.start_size)},
      {"start_rotation", ToJson(main.start_rotation)},
      {"start_color", ToJson(main.start_color)},
      {"gravity_modifier", main.gravity_modifier},
      {"simulation_space", static_cast<int>(main.simulation_space)},
      {"simulation_speed", main.simulation_speed},
      {"max_particles", main.max_particles},
      {"random_seed", main.random_seed},
      {"stop_action", static_cast<int>(main.stop_action)},
  };

  const ParticleEmissionModule& emission = effect.emission;
  json bursts = json::array();
  for (const ParticleBurst& burst : emission.bursts) {
    bursts.push_back({
        {"time", burst.time},
        {"count", ToJson(burst.count)},
        {"cycles", burst.cycles},
        {"interval", burst.interval},
        {"probability", burst.probability},
    });
  }
  j["emission"] = {
      {"enabled", emission.enabled},
      {"rate_over_time", ToJson(emission.rate_over_time)},
      {"rate_over_distance", ToJson(emission.rate_over_distance)},
      {"bursts", bursts},
  };

  const ParticleShapeModule& shape = effect.shape;
  j["shape"] = {
      {"enabled", shape.enabled},
      {"type", static_cast<int>(shape.type)},
      {"radius", shape.radius},
      {"radius_thickness", shape.radius_thickness},
      {"angle", shape.angle},
      {"arc", shape.arc},
      {"box_size", ToJson(shape.box_size)},
      {"position", ToJson(shape.position)},
      {"rotation", ToJson(shape.rotation)},
      {"scale", ToJson(shape.scale)},
      {"randomize_direction", shape.randomize_direction},
      {"spherize_direction", shape.spherize_direction},
  };

  const ParticleVelocityModule& velocity = effect.velocity;
  j["velocity"] = {
      {"enabled", velocity.enabled},
      {"x", ToJson(velocity.x)},
      {"y", ToJson(velocity.y)},
      {"z", ToJson(velocity.z)},
      {"space", static_cast<int>(velocity.space)},
      {"radial", ToJson(velocity.radial)},
      {"speed_multiplier", ToJson(velocity.speed_multiplier)},
  };

  const ParticleForceModule& force = effect.force;
  j["force"] = {
      {"enabled", force.enabled},
      {"x", ToJson(force.x)},
      {"y", ToJson(force.y)},
      {"z", ToJson(force.z)},
      {"space", static_cast<int>(force.space)},
  };

  const ParticleDragModule& drag = effect.drag;
  j["drag"] = {
      {"enabled", drag.enabled},
      {"drag", ToJson(drag.drag)},
      {"multiply_by_size", drag.multiply_by_size},
      {"speed_limit", drag.speed_limit},
      {"limit_dampen", drag.limit_dampen},
  };

  j["color_over_lifetime"] = {
      {"enabled", effect.color_over_lifetime.enabled},
      {"color", ToJson(effect.color_over_lifetime.color)},
  };
  j["size_over_lifetime"] = {
      {"enabled", effect.size_over_lifetime.enabled},
      {"size", ToJson(effect.size_over_lifetime.size)},
  };
  j["rotation_over_lifetime"] = {
      {"enabled", effect.rotation_over_lifetime.enabled},
      {"angular_velocity",
       ToJson(effect.rotation_over_lifetime.angular_velocity)},
  };

  const ParticleNoiseModule& noise = effect.noise;
  j["noise"] = {
      {"enabled", noise.enabled},
      {"strength", ToJson(noise.strength)},
      {"frequency", noise.frequency},
      {"scroll_speed", noise.scroll_speed},
      {"octaves", noise.octaves},
      {"octave_multiplier", noise.octave_multiplier},
      {"octave_scale", noise.octave_scale},
  };

  const ParticleCollisionModule& collision = effect.collision;
  j["collision"] = {
      {"enabled", collision.enabled},
      {"mode", static_cast<int>(collision.mode)},
      {"plane_height", collision.plane_height},
      {"bounce", collision.bounce},
      {"dampen", collision.dampen},
      {"lifetime_loss", collision.lifetime_loss},
      {"radius_scale", collision.radius_scale},
      {"min_kill_speed", collision.min_kill_speed},
      {"collision_mask", collision.collision_mask},
  };

  json sub_list = json::array();
  for (const ParticleSubEmitter& sub : effect.sub_emitters.emitters) {
    sub_list.push_back({
        {"trigger", static_cast<int>(sub.trigger)},
        {"effect", ToJson(sub.effect)},
        {"count", sub.count},
        {"probability", sub.probability},
        {"inherit_velocity", sub.inherit_velocity},
        {"inherit_color", sub.inherit_color},
    });
  }
  j["sub_emitters"] = {
      {"enabled", effect.sub_emitters.enabled},
      {"emitters", sub_list},
  };

  const ParticleTextureSheetModule& sheet = effect.texture_sheet;
  j["texture_sheet"] = {
      {"enabled", sheet.enabled},
      {"tiles_x", sheet.tiles_x},
      {"tiles_y", sheet.tiles_y},
      {"single_row", sheet.single_row},
      {"random_row", sheet.random_row},
      {"row", sheet.row},
      {"frame_over_time", ToJson(sheet.frame_over_time)},
      {"start_frame", ToJson(sheet.start_frame)},
      {"cycles", sheet.cycles},
  };

  const ParticleTrailModule& trails = effect.trails;
  j["trails"] = {
      {"enabled", trails.enabled},
      {"ratio", trails.ratio},
      {"lifetime", ToJson(trails.lifetime)},
      {"min_vertex_distance", trails.min_vertex_distance},
      {"max_points", trails.max_points},
      {"die_with_particle", trails.die_with_particle},
      {"size_affects_width", trails.size_affects_width},
      {"inherit_particle_color", trails.inherit_particle_color},
      {"width_over_trail", ToJson(trails.width_over_trail)},
      {"color_over_trail", ToJson(trails.color_over_trail)},
      {"texture", ToJson(trails.texture)},
  };

  const ParticleLightModule& lights = effect.lights;
  j["lights"] = {
      {"enabled", lights.enabled},
      {"ratio", lights.ratio},
      {"max_lights", lights.max_lights},
      {"range", lights.range},
      {"size_affects_range", lights.size_affects_range},
      {"intensity", lights.intensity},
  };

  const ParticleRendererModule& renderer = effect.renderer;
  j["renderer"] = {
      {"texture", ToJson(renderer.texture)},
      {"blend_mode", static_cast<int>(renderer.blend_mode)},
      {"render_mode", static_cast<int>(renderer.render_mode)},
      {"sort_mode", static_cast<int>(renderer.sort_mode)},
      {"length_scale", renderer.length_scale},
      {"speed_scale", renderer.speed_scale},
      {"soft_distance", renderer.soft_distance},
      {"glow", renderer.glow},
  };
  if (renderer.render_mode == ParticleRenderMode::Mesh) {
    json& renderer_j = j["renderer"];
    renderer_j["mesh_model"] = ToJson(renderer.mesh_model);
    renderer_j["mesh_index"] = renderer.mesh_index;
    renderer_j["mesh_material"] = ToJson(renderer.mesh_material);
    renderer_j["mesh_axis_mode"] = static_cast<int>(renderer.mesh_axis_mode);
    renderer_j["mesh_axis"] = ToJson(renderer.mesh_axis);
    renderer_j["mesh_shadows"] = renderer.mesh_shadows;
  }

  return j;
}

void DeserializeParticleEffect(const json& j, ParticleEffectData& effect) {
  effect = ParticleEffectData{};
  if (!j.is_object()) {
    return;
  }

  const json& main_j = Section(j, "main");
  ParticleMainModule& main = effect.main;
  Read(main_j, "duration", main.duration);
  Read(main_j, "looping", main.looping);
  Read(main_j, "prewarm", main.prewarm);
  Read(main_j, "start_delay", main.start_delay);
  Read(main_j, "start_lifetime", main.start_lifetime);
  Read(main_j, "start_speed", main.start_speed);
  Read(main_j, "start_size", main.start_size);
  Read(main_j, "start_rotation", main.start_rotation);
  Read(main_j, "start_color", main.start_color);
  Read(main_j, "gravity_modifier", main.gravity_modifier);
  Read(main_j, "simulation_space", main.simulation_space);
  Read(main_j, "simulation_speed", main.simulation_speed);
  Read(main_j, "max_particles", main.max_particles);
  Read(main_j, "random_seed", main.random_seed);
  Read(main_j, "stop_action", main.stop_action);

  const json& emission_j = Section(j, "emission");
  ParticleEmissionModule& emission = effect.emission;
  Read(emission_j, "enabled", emission.enabled);
  Read(emission_j, "rate_over_time", emission.rate_over_time);
  Read(emission_j, "rate_over_distance", emission.rate_over_distance);
  auto bursts_it = emission_j.find("bursts");
  if (bursts_it != emission_j.end() && bursts_it->is_array()) {
    for (const json& burst_j : *bursts_it) {
      if (!burst_j.is_object()) {
        continue;
      }
      ParticleBurst burst;
      Read(burst_j, "time", burst.time);
      Read(burst_j, "count", burst.count);
      Read(burst_j, "cycles", burst.cycles);
      Read(burst_j, "interval", burst.interval);
      Read(burst_j, "probability", burst.probability);
      emission.bursts.push_back(std::move(burst));
    }
  }

  const json& shape_j = Section(j, "shape");
  ParticleShapeModule& shape = effect.shape;
  Read(shape_j, "enabled", shape.enabled);
  Read(shape_j, "type", shape.type);
  Read(shape_j, "radius", shape.radius);
  Read(shape_j, "radius_thickness", shape.radius_thickness);
  Read(shape_j, "angle", shape.angle);
  Read(shape_j, "arc", shape.arc);
  Read(shape_j, "box_size", shape.box_size);
  Read(shape_j, "position", shape.position);
  Read(shape_j, "rotation", shape.rotation);
  Read(shape_j, "scale", shape.scale);
  Read(shape_j, "randomize_direction", shape.randomize_direction);
  Read(shape_j, "spherize_direction", shape.spherize_direction);

  const json& velocity_j = Section(j, "velocity");
  ParticleVelocityModule& velocity = effect.velocity;
  Read(velocity_j, "enabled", velocity.enabled);
  Read(velocity_j, "x", velocity.x);
  Read(velocity_j, "y", velocity.y);
  Read(velocity_j, "z", velocity.z);
  Read(velocity_j, "space", velocity.space);
  Read(velocity_j, "radial", velocity.radial);
  Read(velocity_j, "speed_multiplier", velocity.speed_multiplier);

  const json& force_j = Section(j, "force");
  ParticleForceModule& force = effect.force;
  Read(force_j, "enabled", force.enabled);
  Read(force_j, "x", force.x);
  Read(force_j, "y", force.y);
  Read(force_j, "z", force.z);
  Read(force_j, "space", force.space);

  const json& drag_j = Section(j, "drag");
  ParticleDragModule& drag = effect.drag;
  Read(drag_j, "enabled", drag.enabled);
  Read(drag_j, "drag", drag.drag);
  Read(drag_j, "multiply_by_size", drag.multiply_by_size);
  Read(drag_j, "speed_limit", drag.speed_limit);
  Read(drag_j, "limit_dampen", drag.limit_dampen);

  const json& color_j = Section(j, "color_over_lifetime");
  Read(color_j, "enabled", effect.color_over_lifetime.enabled);
  Read(color_j, "color", effect.color_over_lifetime.color);

  const json& size_j = Section(j, "size_over_lifetime");
  Read(size_j, "enabled", effect.size_over_lifetime.enabled);
  Read(size_j, "size", effect.size_over_lifetime.size);

  const json& rotation_j = Section(j, "rotation_over_lifetime");
  Read(rotation_j, "enabled", effect.rotation_over_lifetime.enabled);
  Read(rotation_j, "angular_velocity",
       effect.rotation_over_lifetime.angular_velocity);

  const json& noise_j = Section(j, "noise");
  ParticleNoiseModule& noise = effect.noise;
  Read(noise_j, "enabled", noise.enabled);
  Read(noise_j, "strength", noise.strength);
  Read(noise_j, "frequency", noise.frequency);
  Read(noise_j, "scroll_speed", noise.scroll_speed);
  Read(noise_j, "octaves", noise.octaves);
  Read(noise_j, "octave_multiplier", noise.octave_multiplier);
  Read(noise_j, "octave_scale", noise.octave_scale);

  const json& collision_j = Section(j, "collision");
  ParticleCollisionModule& collision = effect.collision;
  Read(collision_j, "enabled", collision.enabled);
  Read(collision_j, "mode", collision.mode);
  Read(collision_j, "plane_height", collision.plane_height);
  Read(collision_j, "bounce", collision.bounce);
  Read(collision_j, "dampen", collision.dampen);
  Read(collision_j, "lifetime_loss", collision.lifetime_loss);
  Read(collision_j, "radius_scale", collision.radius_scale);
  Read(collision_j, "min_kill_speed", collision.min_kill_speed);
  Read(collision_j, "collision_mask", collision.collision_mask);

  const json& sub_j = Section(j, "sub_emitters");
  Read(sub_j, "enabled", effect.sub_emitters.enabled);
  auto sub_it = sub_j.find("emitters");
  if (sub_it != sub_j.end() && sub_it->is_array()) {
    for (const json& entry : *sub_it) {
      if (!entry.is_object()) {
        continue;
      }
      ParticleSubEmitter sub;
      Read(entry, "trigger", sub.trigger);
      Read(entry, "effect", sub.effect);
      Read(entry, "count", sub.count);
      Read(entry, "probability", sub.probability);
      Read(entry, "inherit_velocity", sub.inherit_velocity);
      Read(entry, "inherit_color", sub.inherit_color);
      effect.sub_emitters.emitters.push_back(sub);
    }
  }

  const json& sheet_j = Section(j, "texture_sheet");
  ParticleTextureSheetModule& sheet = effect.texture_sheet;
  Read(sheet_j, "enabled", sheet.enabled);
  Read(sheet_j, "tiles_x", sheet.tiles_x);
  Read(sheet_j, "tiles_y", sheet.tiles_y);
  Read(sheet_j, "single_row", sheet.single_row);
  Read(sheet_j, "random_row", sheet.random_row);
  Read(sheet_j, "row", sheet.row);
  Read(sheet_j, "frame_over_time", sheet.frame_over_time);
  Read(sheet_j, "start_frame", sheet.start_frame);
  Read(sheet_j, "cycles", sheet.cycles);

  const json& trails_j = Section(j, "trails");
  ParticleTrailModule& trails = effect.trails;
  Read(trails_j, "enabled", trails.enabled);
  Read(trails_j, "ratio", trails.ratio);
  Read(trails_j, "lifetime", trails.lifetime);
  Read(trails_j, "min_vertex_distance", trails.min_vertex_distance);
  Read(trails_j, "max_points", trails.max_points);
  Read(trails_j, "die_with_particle", trails.die_with_particle);
  Read(trails_j, "size_affects_width", trails.size_affects_width);
  Read(trails_j, "inherit_particle_color", trails.inherit_particle_color);
  Read(trails_j, "width_over_trail", trails.width_over_trail);
  Read(trails_j, "color_over_trail", trails.color_over_trail);
  Read(trails_j, "texture", trails.texture);

  const json& lights_j = Section(j, "lights");
  ParticleLightModule& lights = effect.lights;
  Read(lights_j, "enabled", lights.enabled);
  Read(lights_j, "ratio", lights.ratio);
  Read(lights_j, "max_lights", lights.max_lights);
  Read(lights_j, "range", lights.range);
  Read(lights_j, "size_affects_range", lights.size_affects_range);
  Read(lights_j, "intensity", lights.intensity);

  const json& renderer_j = Section(j, "renderer");
  ParticleRendererModule& renderer = effect.renderer;
  Read(renderer_j, "texture", renderer.texture);
  Read(renderer_j, "blend_mode", renderer.blend_mode);
  Read(renderer_j, "render_mode", renderer.render_mode);
  Read(renderer_j, "sort_mode", renderer.sort_mode);
  Read(renderer_j, "length_scale", renderer.length_scale);
  Read(renderer_j, "speed_scale", renderer.speed_scale);
  Read(renderer_j, "soft_distance", renderer.soft_distance);
  Read(renderer_j, "glow", renderer.glow);
  Read(renderer_j, "mesh_model", renderer.mesh_model);
  Read(renderer_j, "mesh_index", renderer.mesh_index);
  Read(renderer_j, "mesh_material", renderer.mesh_material);
  Read(renderer_j, "mesh_axis_mode", renderer.mesh_axis_mode);
  Read(renderer_j, "mesh_axis", renderer.mesh_axis);
  Read(renderer_j, "mesh_shadows", renderer.mesh_shadows);
}

json SerializeParticleCurve(const ParticleCurve& curve) {
  return ToJson(curve);
}

void DeserializeParticleCurve(const json& j, const char* key,
                              ParticleCurve& out) {
  Read(j, key, out);
}

json SerializeParticleGradient(const ParticleGradient& gradient) {
  return ToJson(gradient);
}

void DeserializeParticleGradient(const json& j, const char* key,
                                 ParticleGradient& out) {
  Read(j, key, out);
}

std::vector<AssetHandle> ParticleEffectData::CollectDependencies() const {
  std::vector<AssetHandle> handles;
  auto add = [&handles](const AssetHandle& handle) {
    if (handle.IsValid()) {
      handles.push_back(handle);
    }
  };
  add(renderer.texture);
  add(renderer.mesh_model);
  add(renderer.mesh_material);
  add(trails.texture);
  for (const ParticleSubEmitter& sub : sub_emitters.emitters) {
    add(sub.effect);
  }
  return handles;
}

}  // namespace wiesel
