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
// Created by Metehan Gezer on 24.03.2026.
//

#include "game/w_game_info.h"

#include <nlohmann/json.hpp>

#include "util/w_gamepadcodes.h"
#include "util/w_keycodes.h"
#include "util/w_logger.h"

namespace wiesel {

// --- Input serialization helpers ---

static nlohmann::json SerializeAction(const InputAction& action) {
  nlohmann::json aj;
  aj["name"] = action.name;

  nlohmann::json keys = nlohmann::json::array();
  for (auto k : action.keys) {
    keys.push_back(KeyCodeToString(k));
  }
  aj["keys"] = keys;

  if (!action.buttons.empty()) {
    nlohmann::json btns = nlohmann::json::array();
    for (auto b : action.buttons) {
      btns.push_back(GamepadButtonToString(b));
    }
    aj["buttons"] = btns;
  }
  return aj;
}

static nlohmann::json SerializeAxis(const InputAxisMapping& axis) {
  nlohmann::json axj;
  axj["name"] = axis.name;

  nlohmann::json pos = nlohmann::json::array();
  for (auto k : axis.positive_keys) {
    pos.push_back(KeyCodeToString(k));
  }
  axj["positive_keys"] = pos;

  nlohmann::json neg = nlohmann::json::array();
  for (auto k : axis.negative_keys) {
    neg.push_back(KeyCodeToString(k));
  }
  axj["negative_keys"] = neg;

  if (axis.gamepad_axis >= 0) {
    axj["stick"] = GamepadAxisToString(axis.gamepad_axis);
    if (axis.invert_axis) {
      axj["invert"] = true;
    }
    if (axis.dead_zone != 0.15f) {
      axj["dead_zone"] = axis.dead_zone;
    }
  }

  if (axis.smooth) {
    axj["smooth"] = true;
  }
  axj["gravity"] = axis.gravity;
  axj["sensitivity"] = axis.sensitivity;
  return axj;
}

static InputAction DeserializeAction(const nlohmann::json& aj) {
  InputAction action;
  action.name = aj.value("name", "");

  // Keys: string or legacy integer
  if (aj.contains("keys") && aj["keys"].is_array()) {
    for (auto& k : aj["keys"]) {
      int32_t code = k.is_string() ? StringToKeyCode(k.get<std::string>())
                                   : k.get<int32_t>();
      if (code != KeyUnknown) {
        action.keys.push_back(code);
      }
    }
  }

  // Gamepad buttons
  if (aj.contains("buttons") && aj["buttons"].is_array()) {
    for (auto& b : aj["buttons"]) {
      int32_t btn = b.is_string() ? StringToGamepadButton(b.get<std::string>())
                                  : b.get<int32_t>();
      if (btn >= 0) {
        action.buttons.push_back(btn);
      }
    }
  }
  return action;
}

static InputAxisMapping DeserializeAxis(const nlohmann::json& axj) {
  InputAxisMapping axis;
  axis.name = axj.value("name", "");
  axis.smooth = axj.value("smooth", false);
  axis.gravity = axj.value("gravity", 3.0f);
  axis.sensitivity = axj.value("sensitivity", 3.0f);

  auto parse_key = [](const nlohmann::json& k) -> int32_t {
    return k.is_string() ? StringToKeyCode(k.get<std::string>())
                         : k.get<int32_t>();
  };

  if (axj.contains("positive_keys") && axj["positive_keys"].is_array()) {
    for (auto& k : axj["positive_keys"]) {
      int32_t code = parse_key(k);
      if (code != KeyUnknown) {
        axis.positive_keys.push_back(code);
      }
    }
  }
  if (axj.contains("negative_keys") && axj["negative_keys"].is_array()) {
    for (auto& k : axj["negative_keys"]) {
      int32_t code = parse_key(k);
      if (code != KeyUnknown) {
        axis.negative_keys.push_back(code);
      }
    }
  }

  // Gamepad axis
  if (axj.contains("stick") && axj["stick"].is_string()) {
    axis.gamepad_axis = StringToGamepadAxis(axj["stick"].get<std::string>());
    axis.invert_axis = axj.value("invert", false);
    axis.dead_zone = axj.value("dead_zone", 0.15f);
  }

  return axis;
}

// --- Render options serialization ---

static void SerializeRenderOptions(nlohmann::json& j,
                                   const RenderOptionsSerialized& opts) {
  j["render_options"] = {
      {"ambient_color",
       {opts.ambient_color.x, opts.ambient_color.y, opts.ambient_color.z}},
      {"ambient_intensity", opts.ambient_intensity},
      {"ssao_enabled", opts.ssao_enabled},
      {"ssao_radius", opts.ssao_radius},
      {"ssao_bias", opts.ssao_bias},
      {"ssao_strength", opts.ssao_strength},
      {"reflections_enabled", opts.reflections_enabled},
      {"reflection_distance", opts.reflection_distance},
      {"reflection_max_roughness", opts.reflection_max_roughness},
      {"reflection_strength", opts.reflection_strength},
      {"particle_lights_enabled", opts.particle_lights_enabled},
      {"ibl_enabled", opts.ibl_enabled},
      {"exposure", opts.exposure},
      {"bloom_enabled", opts.bloom_enabled},
      {"bloom_threshold", opts.bloom_threshold},
      {"bloom_intensity", opts.bloom_intensity},
      {"bloom_scatter", opts.bloom_scatter},
      {"bloom_tint", {opts.bloom_tint.x, opts.bloom_tint.y, opts.bloom_tint.z}},
      {"bloom_clamp", opts.bloom_clamp},
      {"bloom_high_quality", opts.bloom_high_quality},
      {"bloom_selective", opts.bloom_selective},
      {"motion_blur_enabled", opts.motion_blur_enabled},
      {"motion_blur_strength", opts.motion_blur_strength},
      {"motion_blur_samples", opts.motion_blur_samples},
      {"toon_enabled", opts.toon_enabled},
      {"toon_bands", opts.toon_bands},
      {"toon_edge_threshold", opts.toon_edge_threshold},
      {"toon_edge_strength", opts.toon_edge_strength},
      {"shadows_enabled", opts.shadows_enabled},
      {"vsync", opts.vsync},
      {"aa_mode", opts.aa_mode},
      {"msaa_mode", opts.msaa_mode},
      {"shadow_resolution", opts.shadow_resolution},
      {"anisotropic_filtering", opts.anisotropic_filtering},
      {"texture_quality", opts.texture_quality},
      {"character_texture_quality", opts.character_texture_quality},
      {"render_scale", opts.render_scale},
      {"lod_pixel_error", opts.lod_pixel_error},
      {"fog_quality", opts.fog_quality},
  };
}

static void DeserializeRenderOptions(const nlohmann::json& j,
                                     RenderOptionsSerialized& opts) {
  if (!j.contains("render_options")) {
    return;
  }
  auto& ro = j["render_options"];
  if (ro.contains("ambient_color") && ro["ambient_color"].is_array()) {
    opts.ambient_color = {ro["ambient_color"][0], ro["ambient_color"][1],
                          ro["ambient_color"][2]};
  }
  opts.ambient_intensity = ro.value("ambient_intensity", 0.3f);
  opts.ssao_enabled = ro.value("ssao_enabled", true);
  opts.ssao_radius = ro.value("ssao_radius", 1.5f);
  opts.ssao_bias = ro.value("ssao_bias", 0.002f);
  opts.ssao_strength = ro.value("ssao_strength", 1.5f);
  opts.reflections_enabled = ro.value("reflections_enabled", false);
  opts.reflection_distance = ro.value("reflection_distance", 20.0f);
  opts.reflection_max_roughness = ro.value("reflection_max_roughness", 0.6f);
  opts.reflection_strength = ro.value("reflection_strength", 1.0f);
  opts.particle_lights_enabled = ro.value("particle_lights_enabled", true);
  opts.ibl_enabled = ro.value("ibl_enabled", true);
  opts.exposure = ro.value("exposure", 1.0f);
  opts.bloom_enabled = ro.value("bloom_enabled", false);
  opts.bloom_threshold = ro.value("bloom_threshold", 0.7f);
  opts.bloom_intensity = ro.value("bloom_intensity", 0.6f);
  opts.bloom_scatter = ro.value("bloom_scatter", 0.65f);
  if (ro.contains("bloom_tint") && ro["bloom_tint"].is_array()) {
    opts.bloom_tint = {ro["bloom_tint"][0], ro["bloom_tint"][1],
                       ro["bloom_tint"][2]};
  }
  opts.bloom_clamp = ro.value("bloom_clamp", 65535.0f);
  opts.bloom_high_quality = ro.value("bloom_high_quality", false);
  opts.bloom_selective = ro.value("bloom_selective", false);
  opts.motion_blur_enabled = ro.value("motion_blur_enabled", false);
  opts.motion_blur_strength = ro.value("motion_blur_strength", 1.0f);
  opts.motion_blur_samples = ro.value("motion_blur_samples", 8);
  opts.toon_enabled = ro.value("toon_enabled", false);
  opts.toon_bands = ro.value("toon_bands", 4);
  opts.toon_edge_threshold = ro.value("toon_edge_threshold", 0.1f);
  opts.toon_edge_strength = ro.value("toon_edge_strength", 0.8f);
  opts.shadows_enabled = ro.value("shadows_enabled", true);
  opts.vsync = ro.value("vsync", false);
  opts.aa_mode = ro.value("aa_mode", 0);
  opts.msaa_mode = ro.value("msaa_mode", 0);
  opts.shadow_resolution = ro.value("shadow_resolution", 4096);
  opts.anisotropic_filtering = ro.value("anisotropic_filtering", 16);
  opts.texture_quality = ro.value("texture_quality", 0);
  opts.character_texture_quality =
      ro.value("character_texture_quality", opts.texture_quality);
  opts.render_scale = ro.value("render_scale", 1.0f);
  opts.lod_pixel_error = ro.value("lod_pixel_error", 1.0f);
  opts.fog_quality = ro.value("fog_quality", 2);
}

// --- Input settings serialization ---

static void SerializeInputSettings(nlohmann::json& j,
                                   const InputSettings& input) {
  nlohmann::json ij;
  ij["mouse_sensitivity_x"] = input.mouse_sensitivity_x;
  ij["mouse_sensitivity_y"] = input.mouse_sensitivity_y;

  nlohmann::json contexts_json = nlohmann::json::object();
  for (auto& [ctx_name, ctx] : input.contexts) {
    nlohmann::json cj;

    nlohmann::json actions_json = nlohmann::json::array();
    for (auto& action : ctx.actions) {
      actions_json.push_back(SerializeAction(action));
    }
    cj["actions"] = actions_json;

    nlohmann::json axes_json = nlohmann::json::array();
    for (auto& axis : ctx.axes) {
      axes_json.push_back(SerializeAxis(axis));
    }
    cj["axes"] = axes_json;

    contexts_json[ctx_name] = cj;
  }
  ij["contexts"] = contexts_json;
  j["input"] = ij;
}

static void DeserializeInputSettings(const nlohmann::json& j,
                                     InputSettings& input) {
  if (!j.contains("input")) {
    return;
  }
  auto& ij = j["input"];
  input.mouse_sensitivity_x = ij.value("mouse_sensitivity_x", 80.0f);
  input.mouse_sensitivity_y = ij.value("mouse_sensitivity_y", 80.0f);

  if (ij.contains("contexts") && ij["contexts"].is_object()) {
    for (auto& [ctx_name, ctx_json] : ij["contexts"].items()) {
      InputContext ctx;
      ctx.name = ctx_name;

      if (ctx_json.contains("actions") && ctx_json["actions"].is_array()) {
        for (auto& aj : ctx_json["actions"]) {
          auto action = DeserializeAction(aj);
          if (!action.name.empty()) {
            ctx.actions.push_back(std::move(action));
          }
        }
      }
      if (ctx_json.contains("axes") && ctx_json["axes"].is_array()) {
        for (auto& axj : ctx_json["axes"]) {
          auto axis = DeserializeAxis(axj);
          if (!axis.name.empty()) {
            ctx.axes.push_back(std::move(axis));
          }
        }
      }
      input.contexts[ctx_name] = std::move(ctx);
    }
  }

  // Legacy: flat actions/axes at input root -> migrate into "keyboard" context
  if (!ij.contains("contexts") &&
      (ij.contains("actions") || ij.contains("axes"))) {
    InputContext legacy;
    legacy.name = "keyboard";
    if (ij.contains("actions") && ij["actions"].is_array()) {
      for (auto& aj : ij["actions"]) {
        auto action = DeserializeAction(aj);
        if (!action.name.empty()) {
          legacy.actions.push_back(std::move(action));
        }
      }
    }
    if (ij.contains("axes") && ij["axes"].is_array()) {
      for (auto& axj : ij["axes"]) {
        auto axis = DeserializeAxis(axj);
        if (!axis.name.empty()) {
          legacy.axes.push_back(std::move(axis));
        }
      }
    }
    input.contexts["keyboard"] = std::move(legacy);
  }
}

// --- GameInfo ---

std::string GameInfo::DataDirectoryName() const {
  std::string result;
  for (char c : name) {
    bool keep = std::isalnum(static_cast<unsigned char>(c)) || c == ' ' ||
                c == '-' || c == '_' || c == '.';
    result += keep ? c : '_';
  }
  // Windows refuses names that end in a dot or a space, and a name of dots
  // alone would point at a parent directory.
  size_t first = result.find_first_not_of(" .");
  if (first == std::string::npos) {
    return "Game";
  }
  size_t last = result.find_last_not_of(" .");
  return result.substr(first, last - first + 1);
}

std::unique_ptr<GameInfo> GameInfo::Load(const std::filesystem::path& path) {
  std::ifstream file(path);
  if (!file.is_open()) {
    LOG_ERROR("Failed to open game info file: {}", path.string());
    return nullptr;
  }

  nlohmann::json j;
  try {
    file >> j;
  } catch (const nlohmann::json::parse_error& e) {
    LOG_ERROR("Failed to parse game info file: {}", e.what());
    return nullptr;
  }

  auto info = std::make_unique<GameInfo>();
  info->name = j.value("name", "Untitled Game");
  info->version = j.value("version", "1.0.0");
  info->icon = AssetHandle::FromString(j.value("icon", ""));
  info->start_scene = AssetHandle::FromString(j.value("start_scene", ""));
  DeserializeRenderOptions(j, info->render_options);
  DeserializeInputSettings(j, info->input);
  if (auto it = j.find("matchmaking"); it != j.end() && it->is_object()) {
    info->matchmaking = MatchmakingSettings{.rules = *it};
  }
  info->discord_application_id = j.value("discord_application_id", "");
  if (auto it = j.find("developer_tools"); it != j.end() && it->is_object()) {
    info->developer_tools = {.console = it->value("console", false),
                             .profiler = it->value("profiler", false)};
  }
  if (j.contains("search_paths") && j["search_paths"].is_array()) {
    for (const auto& sp : j["search_paths"]) {
      info->search_paths.push_back(sp.get<std::string>());
    }
  }
  info->compatibility =
      j.value("compatibility", std::vector<std::string>());
  info->source = {.commit = j.value("commit", ""),
                  .compatibility = j.value("compatibility_hash", "")};
  if (auto it = j.find("platforms"); it != j.end() && it->is_object()) {
    for (const auto& [name, values] : it->items()) {
      PlatformProfile profile = PlatformProfile::Default(name);
      profile.Read(values);
      info->platforms.emplace(name, std::move(profile));
    }
  }
  info->platform = j.value("platform", "");
  return info;
}

PlatformProfile GameInfo::FindPlatform(const std::string& name) const {
  const auto it = platforms.find(name);
  return it != platforms.end() ? it->second : PlatformProfile::Default(name);
}

bool GameInfo::Save(const std::filesystem::path& path) const {
  nlohmann::json j;
  j["name"] = name;
  j["version"] = version;
  j["icon"] = icon.IsValid() ? icon.ToString() : "";
  j["start_scene"] = start_scene.IsValid() ? start_scene.ToString() : "";
  SerializeRenderOptions(j, render_options);
  SerializeInputSettings(j, input);
  if (matchmaking) {
    j["matchmaking"] = matchmaking->rules;
  }
  if (!discord_application_id.empty()) {
    j["discord_application_id"] = discord_application_id;
  }
  if (developer_tools.console || developer_tools.profiler) {
    j["developer_tools"] = {{"console", developer_tools.console},
                            {"profiler", developer_tools.profiler}};
  }
  if (!search_paths.empty()) {
    j["search_paths"] = nlohmann::json::array();
    for (const auto& sp : search_paths) {
      j["search_paths"].push_back(sp);
    }
  }
  if (!compatibility.empty()) {
    j["compatibility"] = compatibility;
  }
  if (!source.commit.empty()) {
    j["commit"] = source.commit;
  }
  if (!source.compatibility.empty()) {
    j["compatibility_hash"] = source.compatibility;
  }
  for (const auto& [name, profile] : platforms) {
    j["platforms"][name] = profile.Write();
  }
  if (!platform.empty()) {
    j["platform"] = platform;
  }

  std::ofstream file(path);
  if (!file.is_open()) {
    LOG_ERROR("Failed to save game info file: {}", path.string());
    return false;
  }
  file << j.dump(2);
  return true;
}

}  // namespace wiesel
