//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "script/w_scriptglue.h"
#include "script/mono/w_mono_util.h"
#include "util/w_build_info.h"
#include "util/w_dialogs.h"
#include "util/w_discord_rpc.h"
#include "util/w_logger.h"
#include "util/w_vfs.h"
#include "w_engine.h"

#ifdef __APPLE__
#include <sys/stat.h>
#endif

#include <imgui.h>
#include <urkern/platform.h>
#include "asset/w_asset_manager.h"
#include "audio/w_audio.h"
#include "cursor/w_cursor.h"
#include "game/w_game_info.h"
#include "input/w_input.h"
#include "math/w_math.h"
#include "networking/w_network.h"
#include "networking/w_network_scene_manager.h"
#include "networking/w_replication_types.h"
#include "particles/w_line_renderer.h"
#include "scene/w_fog.h"
#include "particles/w_particle_component.h"
#include "particles/w_particle_emitter.h"
#include "physics/w_character_controller.h"
#include "physics/w_collider.h"
#include "physics/w_constraint.h"
#include "physics/w_physics_world.h"
#include "physics/w_rigidbody.h"
#include "rendering/w_billboard_renderer.h"
#include "rendering/w_billboard_text.h"
#include "rendering/w_mesh.h"
#include "rendering/w_model_node.h"
#include "rendering/w_quality_preset.h"
#include "rendering/w_sprite.h"
#include "scene/w_entity.h"
#include "scene/w_prefab.h"
#include "scene/w_scene.h"
#include "scene/w_scene_manager.h"
#include "script/mono/w_monobehavior.h"
#include "script/w_script_field_registry.h"
#include "systems/w_animation_system.h"
#include "systems/w_particle_system.h"
#include "ui/w_canvas.h"
#include "ui/w_ui_document.h"
#include "util/w_logger.h"
#include "w_engine.h"
#include "znet/buffer.h"

namespace wiesel {

static std::string ReadString(MonoString* string) {
  if (!string) {
    return "";
  }
  char* chars = mono_string_to_utf8(string);
  std::string result = chars;
  mono_free(chars);
  return result;
}

// The handle a script passes as text, invalid for null.
static AssetHandle ReadAssetHandle(MonoString* text) {
  if (!text) {
    return {};
  }
  char* cstr = mono_string_to_utf8(text);
  AssetHandle handle = AssetHandle::FromString(cstr);
  mono_free(cstr);
  return handle;
}

#define WIESEL_ADD_INTERNAL_CALL(name)                     \
  mono_add_internal_call("WieselEngine.Internals::" #name, \
                         reinterpret_cast<void*>(Internals_##name))

float Internals_Input_GetAxis(MonoString* str) {
  char* cstr = mono_string_to_utf8(str);
  float value = Engine::input().GetAxis(cstr);
  mono_free(cstr);
  return value;
}

bool Internals_Input_GetKey(MonoString* str) {
  char* cstr = mono_string_to_utf8(str);
  bool value = Engine::input().GetAction(cstr);
  mono_free(cstr);
  return value;
}

// Headless has no window and so no cursor. Scripts still run there, and a
// game that captures the cursor on start should not be the reason a headless
// test cannot run.
void Internals_Input_SetCursorMode(uint16_t mode) {
  if (!Engine::window()) {
    return;
  }
  auto cursor_mode = static_cast<CursorMode>(mode);
  Engine::window()->SetCursorMode(cursor_mode);
  if (cursor_mode == CursorModeRelative) {
    Engine::window()->SetCursorCaptureSource(CursorCaptureSource::Game);
  } else {
    Engine::window()->SetCursorCaptureSource(CursorCaptureSource::None);
  }
}

uint16_t Internals_Input_GetCursorMode() {
  if (!Engine::window()) {
    return static_cast<uint16_t>(CursorModeNormal);
  }
  uint16_t cursor_mode = Engine::window()->GetCursorMode();
  return cursor_mode;
}

bool Internals_Input_GetKeyDown(MonoString* str) {
  char* cstr = mono_string_to_utf8(str);
  bool value = Engine::input().GetActionDown(cstr);
  mono_free(cstr);
  return value;
}

bool Internals_Input_GetKeyUp(MonoString* str) {
  char* cstr = mono_string_to_utf8(str);
  bool value = Engine::input().GetActionUp(cstr);
  mono_free(cstr);
  return value;
}

bool Internals_Input_IsKeyHeld(int key) {
  return Engine::input().IsKeyPressed(static_cast<KeyCode>(key));
}

MonoString* Internals_Input_GetKeyName(int key) {
  const std::string name =
      Engine::window()
          ? Engine::window()->GetKeyName(static_cast<KeyCode>(key))
          : "";
  return mono_string_new(Engine::script_manager().app_domain(), name.c_str());
}

MonoString* Internals_Input_GetClipboard() {
  const std::string text =
      Engine::window() ? Engine::window()->GetClipboardText() : "";
  return mono_string_new(Engine::script_manager().app_domain(), text.c_str());
}

void Internals_Input_SetClipboard(MonoString* text) {
  if (Engine::window()) {
    Engine::window()->SetClipboardText(ToString(text));
  }
}

// Common guard: validates scene pointer before dereferencing.
// Prevents crashes when C# code calls internal methods before entity is set up.
#define VALIDATE_SCENE_OR_RETURN(scene_ptr, entity_id, retval) \
  if (scene_ptr == 0)                                          \
    return retval;                                             \
  Scene* scene = reinterpret_cast<Scene*>(scene_ptr);          \
  entt::entity handle = static_cast<entt::entity>(entity_id);  \
  if (!scene->GetRegistry().valid(handle))                     \
  return retval

// --- AudioSourceComponent bindings ---

#define GET_AUDIO_SRC_OR_RETURN(scene_ptr, entity_id, retval) \
  VALIDATE_SCENE_OR_RETURN(scene_ptr, entity_id, retval);     \
  if (!scene->HasComponent<AudioSourceComponent>(handle))     \
    return retval;                                            \
  auto& src = scene->GetComponent<AudioSourceComponent>(handle)

void Internals_AudioSource_Play(uint64_t scene_ptr, uint64_t entity_id) {
  GET_AUDIO_SRC_OR_RETURN(scene_ptr, entity_id, );
  if (src.playing_handle_.IsValid()) {
    Engine::audio().Stop(src.playing_handle_);
  }
  auto& transform = scene->GetComponent<TransformComponent>(handle);
  src.playing_handle_ =
      Engine::audio().Play(src.clip, src.MakeParams(transform.GetPosition()));
}

void Internals_AudioSource_PlayClip(uint64_t scene_ptr, uint64_t entity_id,
                                    MonoString* clip_handle) {
  GET_AUDIO_SRC_OR_RETURN(scene_ptr, entity_id, );
  char* cstr = mono_string_to_utf8(clip_handle);
  AssetHandle clip = AssetHandle::FromString(cstr);
  mono_free(cstr);
  if (src.playing_handle_.IsValid()) {
    Engine::audio().Stop(src.playing_handle_);
  }
  auto& transform = scene->GetComponent<TransformComponent>(handle);
  src.playing_handle_ =
      Engine::audio().Play(clip, src.MakeParams(transform.GetPosition()));
}

void Internals_AudioSource_Stop(uint64_t scene_ptr, uint64_t entity_id) {
  GET_AUDIO_SRC_OR_RETURN(scene_ptr, entity_id, );
  if (src.playing_handle_.IsValid()) {
    Engine::audio().Stop(src.playing_handle_);
    src.playing_handle_ = {};
  }
}

bool Internals_AudioSource_GetIsPlaying(uint64_t scene_ptr,
                                        uint64_t entity_id) {
  GET_AUDIO_SRC_OR_RETURN(scene_ptr, entity_id, false);
  return Engine::audio().IsPlaying(src.playing_handle_);
}

float Internals_AudioSource_GetVolume(uint64_t scene_ptr, uint64_t entity_id) {
  GET_AUDIO_SRC_OR_RETURN(scene_ptr, entity_id, 0.0f);
  return src.volume;
}

void Internals_AudioSource_SetVolume(uint64_t scene_ptr, uint64_t entity_id,
                                     float v) {
  GET_AUDIO_SRC_OR_RETURN(scene_ptr, entity_id, );
  src.volume = v;
  Engine::audio().SetSoundVolume(src.playing_handle_, v);
}

float Internals_AudioSource_GetPitch(uint64_t scene_ptr, uint64_t entity_id) {
  GET_AUDIO_SRC_OR_RETURN(scene_ptr, entity_id, 1.0f);
  return src.pitch;
}

void Internals_AudioSource_SetPitch(uint64_t scene_ptr, uint64_t entity_id,
                                    float v) {
  GET_AUDIO_SRC_OR_RETURN(scene_ptr, entity_id, );
  src.pitch = v;
  Engine::audio().SetSoundPitch(src.playing_handle_, v);
}

bool Internals_AudioSource_GetLoop(uint64_t scene_ptr, uint64_t entity_id) {
  GET_AUDIO_SRC_OR_RETURN(scene_ptr, entity_id, false);
  return src.loop;
}

void Internals_AudioSource_SetLoop(uint64_t scene_ptr, uint64_t entity_id,
                                   bool v) {
  GET_AUDIO_SRC_OR_RETURN(scene_ptr, entity_id, );
  src.loop = v;
}

bool Internals_AudioSource_GetMute(uint64_t scene_ptr, uint64_t entity_id) {
  GET_AUDIO_SRC_OR_RETURN(scene_ptr, entity_id, false);
  return src.mute;
}

void Internals_AudioSource_SetMute(uint64_t scene_ptr, uint64_t entity_id,
                                   bool v) {
  GET_AUDIO_SRC_OR_RETURN(scene_ptr, entity_id, );
  src.mute = v;
}

float Internals_AudioSource_GetSpatialBlend(uint64_t scene_ptr,
                                            uint64_t entity_id) {
  GET_AUDIO_SRC_OR_RETURN(scene_ptr, entity_id, 0.0f);
  return src.spatial_blend;
}

void Internals_AudioSource_SetSpatialBlend(uint64_t scene_ptr,
                                           uint64_t entity_id, float v) {
  GET_AUDIO_SRC_OR_RETURN(scene_ptr, entity_id, );
  src.spatial_blend = v;
}

#undef GET_AUDIO_SRC

// --- LightDirect bindings ---

#define GET_LDIR_OR_RETURN(sp, eid, retval)               \
  VALIDATE_SCENE_OR_RETURN(sp, eid, retval);              \
  if (!scene->HasComponent<LightDirectComponent>(handle)) \
    return retval;                                        \
  auto& light = scene->GetComponent<LightDirectComponent>(handle)

float Internals_LightDirect_GetColorR(uint64_t sp, uint64_t eid) {
  GET_LDIR_OR_RETURN(sp, eid, 1.0f);
  return light.light_data.base.color.r;
}

float Internals_LightDirect_GetColorG(uint64_t sp, uint64_t eid) {
  GET_LDIR_OR_RETURN(sp, eid, 1.0f);
  return light.light_data.base.color.g;
}

float Internals_LightDirect_GetColorB(uint64_t sp, uint64_t eid) {
  GET_LDIR_OR_RETURN(sp, eid, 1.0f);
  return light.light_data.base.color.b;
}

void Internals_LightDirect_SetColorR(uint64_t sp, uint64_t eid, float v) {
  GET_LDIR_OR_RETURN(sp, eid, );
  light.light_data.base.color.r = v;
}

void Internals_LightDirect_SetColorG(uint64_t sp, uint64_t eid, float v) {
  GET_LDIR_OR_RETURN(sp, eid, );
  light.light_data.base.color.g = v;
}

void Internals_LightDirect_SetColorB(uint64_t sp, uint64_t eid, float v) {
  GET_LDIR_OR_RETURN(sp, eid, );
  light.light_data.base.color.b = v;
}

float Internals_LightDirect_GetAmbient(uint64_t sp, uint64_t eid) {
  GET_LDIR_OR_RETURN(sp, eid, 0.2f);
  return light.light_data.base.ambient;
}

void Internals_LightDirect_SetAmbient(uint64_t sp, uint64_t eid, float v) {
  GET_LDIR_OR_RETURN(sp, eid, );
  light.light_data.base.ambient = v;
}

float Internals_LightDirect_GetDiffuse(uint64_t sp, uint64_t eid) {
  GET_LDIR_OR_RETURN(sp, eid, 1.0f);
  return light.light_data.base.diffuse;
}

void Internals_LightDirect_SetDiffuse(uint64_t sp, uint64_t eid, float v) {
  GET_LDIR_OR_RETURN(sp, eid, );
  light.light_data.base.diffuse = v;
}

float Internals_LightDirect_GetSpecular(uint64_t sp, uint64_t eid) {
  GET_LDIR_OR_RETURN(sp, eid, 0.85f);
  return light.light_data.base.specular;
}

void Internals_LightDirect_SetSpecular(uint64_t sp, uint64_t eid, float v) {
  GET_LDIR_OR_RETURN(sp, eid, );
  light.light_data.base.specular = v;
}

float Internals_LightDirect_GetDensity(uint64_t sp, uint64_t eid) {
  GET_LDIR_OR_RETURN(sp, eid, 1.0f);
  return light.light_data.base.density;
}

void Internals_LightDirect_SetDensity(uint64_t sp, uint64_t eid, float v) {
  GET_LDIR_OR_RETURN(sp, eid, );
  light.light_data.base.density = v;
}

float Internals_LightDirect_GetShadowSoftness(uint64_t sp, uint64_t eid) {
  GET_LDIR_OR_RETURN(sp, eid, 1.0f);
  return light.light_data.shadow_softness;
}

void Internals_LightDirect_SetShadowSoftness(uint64_t sp, uint64_t eid,
                                             float v) {
  GET_LDIR_OR_RETURN(sp, eid, );
  light.light_data.shadow_softness = std::max(v, 0.0f);
}

bool Internals_LightDirect_GetCastShadows(uint64_t sp, uint64_t eid) {
  GET_LDIR_OR_RETURN(sp, eid, false);
  return light.light_data.cast_shadows != 0;
}

void Internals_LightDirect_SetCastShadows(uint64_t sp, uint64_t eid, bool v) {
  GET_LDIR_OR_RETURN(sp, eid, );
  light.light_data.cast_shadows = v ? 1 : 0;
}

#undef GET_LDIR_OR_RETURN

// --- LightPoint bindings ---

#define GET_LPOINT_OR_RETURN(sp, eid, retval)            \
  VALIDATE_SCENE_OR_RETURN(sp, eid, retval);             \
  if (!scene->HasComponent<LightPointComponent>(handle)) \
    return retval;                                       \
  auto& light = scene->GetComponent<LightPointComponent>(handle)

float Internals_LightPoint_GetColorR(uint64_t sp, uint64_t eid) {
  GET_LPOINT_OR_RETURN(sp, eid, 1.0f);
  return light.light_data.base.color.r;
}

float Internals_LightPoint_GetColorG(uint64_t sp, uint64_t eid) {
  GET_LPOINT_OR_RETURN(sp, eid, 1.0f);
  return light.light_data.base.color.g;
}

float Internals_LightPoint_GetColorB(uint64_t sp, uint64_t eid) {
  GET_LPOINT_OR_RETURN(sp, eid, 1.0f);
  return light.light_data.base.color.b;
}

void Internals_LightPoint_SetColorR(uint64_t sp, uint64_t eid, float v) {
  GET_LPOINT_OR_RETURN(sp, eid, );
  light.light_data.base.color.r = v;
}

void Internals_LightPoint_SetColorG(uint64_t sp, uint64_t eid, float v) {
  GET_LPOINT_OR_RETURN(sp, eid, );
  light.light_data.base.color.g = v;
}

void Internals_LightPoint_SetColorB(uint64_t sp, uint64_t eid, float v) {
  GET_LPOINT_OR_RETURN(sp, eid, );
  light.light_data.base.color.b = v;
}

float Internals_LightPoint_GetAmbient(uint64_t sp, uint64_t eid) {
  GET_LPOINT_OR_RETURN(sp, eid, 0.2f);
  return light.light_data.base.ambient;
}

void Internals_LightPoint_SetAmbient(uint64_t sp, uint64_t eid, float v) {
  GET_LPOINT_OR_RETURN(sp, eid, );
  light.light_data.base.ambient = v;
}

float Internals_LightPoint_GetDiffuse(uint64_t sp, uint64_t eid) {
  GET_LPOINT_OR_RETURN(sp, eid, 1.0f);
  return light.light_data.base.diffuse;
}

void Internals_LightPoint_SetDiffuse(uint64_t sp, uint64_t eid, float v) {
  GET_LPOINT_OR_RETURN(sp, eid, );
  light.light_data.base.diffuse = v;
}

float Internals_LightPoint_GetSpecular(uint64_t sp, uint64_t eid) {
  GET_LPOINT_OR_RETURN(sp, eid, 0.85f);
  return light.light_data.base.specular;
}

void Internals_LightPoint_SetSpecular(uint64_t sp, uint64_t eid, float v) {
  GET_LPOINT_OR_RETURN(sp, eid, );
  light.light_data.base.specular = v;
}

float Internals_LightPoint_GetDensity(uint64_t sp, uint64_t eid) {
  GET_LPOINT_OR_RETURN(sp, eid, 1.0f);
  return light.light_data.base.density;
}

void Internals_LightPoint_SetDensity(uint64_t sp, uint64_t eid, float v) {
  GET_LPOINT_OR_RETURN(sp, eid, );
  light.light_data.base.density = v;
}

float Internals_LightPoint_GetConstant(uint64_t sp, uint64_t eid) {
  GET_LPOINT_OR_RETURN(sp, eid, 1.0f);
  return light.light_data.constant;
}

void Internals_LightPoint_SetConstant(uint64_t sp, uint64_t eid, float v) {
  GET_LPOINT_OR_RETURN(sp, eid, );
  light.light_data.constant = v;
}

float Internals_LightPoint_GetLinear(uint64_t sp, uint64_t eid) {
  GET_LPOINT_OR_RETURN(sp, eid, 0.09f);
  return light.light_data.linear;
}

void Internals_LightPoint_SetLinear(uint64_t sp, uint64_t eid, float v) {
  GET_LPOINT_OR_RETURN(sp, eid, );
  light.light_data.linear = v;
}

float Internals_LightPoint_GetExp(uint64_t sp, uint64_t eid) {
  GET_LPOINT_OR_RETURN(sp, eid, 0.032f);
  return light.light_data.exp;
}

void Internals_LightPoint_SetExp(uint64_t sp, uint64_t eid, float v) {
  GET_LPOINT_OR_RETURN(sp, eid, );
  light.light_data.exp = v;
}

float Internals_LightPoint_GetRange(uint64_t sp, uint64_t eid) {
  GET_LPOINT_OR_RETURN(sp, eid, 0.0f);
  return light.light_data.range;
}

void Internals_LightPoint_SetRange(uint64_t sp, uint64_t eid, float v) {
  GET_LPOINT_OR_RETURN(sp, eid, );
  light.light_data.range = v;
}

bool Internals_LightPoint_GetCastShadows(uint64_t sp, uint64_t eid) {
  GET_LPOINT_OR_RETURN(sp, eid, true);
  return light.light_data.cast_shadows != 0;
}

void Internals_LightPoint_SetCastShadows(uint64_t sp, uint64_t eid, bool v) {
  GET_LPOINT_OR_RETURN(sp, eid, );
  light.light_data.cast_shadows = v ? 1 : 0;
}

#undef GET_LPOINT_OR_RETURN

// --- Entity AddComponent/RemoveComponent ---

void Internals_Entity_AddComponent(uint64_t scene_ptr, uint64_t entity_id,
                                   MonoString* name) {
  if (scene_ptr == 0) {
    return;
  }
  Scene* scene = reinterpret_cast<Scene*>(scene_ptr);
  entt::entity handle = static_cast<entt::entity>(entity_id);
  if (!scene->HasEntity(handle)) {
    return;
  }
  char* cstr = mono_string_to_utf8(name);
  Engine::script_manager().AddComponentByName(scene, handle, cstr);
  mono_free(cstr);
}

void Internals_Entity_RemoveComponent(uint64_t scene_ptr, uint64_t entity_id,
                                      MonoString* name) {
  if (scene_ptr == 0) {
    return;
  }
  Scene* scene = reinterpret_cast<Scene*>(scene_ptr);
  entt::entity handle = static_cast<entt::entity>(entity_id);
  if (!scene->HasEntity(handle)) {
    return;
  }
  char* cstr = mono_string_to_utf8(name);
  Engine::script_manager().RemoveComponentByName(scene, handle, cstr);
  mono_free(cstr);
}

// --- Mouse bindings ---

int Internals_Input_GetMouseX() {
  return Engine::input().GetMouseX();
}

int Internals_Input_GetMouseY() {
  return Engine::input().GetMouseY();
}

bool Internals_Input_GetMouseButton(int button) {
  return Engine::input().IsMouseButtonPressed(static_cast<MouseCode>(button));
}

bool Internals_Input_GetMouseButtonDown(int button) {
  return Engine::input().IsMouseButtonDown(static_cast<MouseCode>(button));
}

bool Internals_Input_GetMouseButtonUp(int button) {
  return Engine::input().IsMouseButtonUp(static_cast<MouseCode>(button));
}

// --- Touchscreen bindings ---

int Internals_Input_GetTouchCount() {
  return static_cast<int>(Engine::input().touches().size());
}

bool Internals_Input_GetTouch(int index, int* id, float* x, float* y) {
  const std::vector<Touch>& touches = Engine::input().touches();
  if (index < 0 || index >= static_cast<int>(touches.size())) {
    return false;
  }
  *id = touches[index].id;
  *x = touches[index].position.x;
  *y = touches[index].position.y;
  return true;
}

bool Internals_Input_HasTouchscreen() {
  const std::shared_ptr<AppWindow> window = Engine::window();
  return window && window->HasTouchscreen();
}

void Internals_Input_ShowKeyboard(bool shown) {
  if (const std::shared_ptr<AppWindow> window = Engine::window()) {
    window->ShowKeyboard(shown);
  }
}

void Internals_Screen_GetSafeInsets(float* left, float* top, float* right,
                                    float* bottom) {
  const std::shared_ptr<AppWindow> window = Engine::window();
  const Insets insets = window ? window->GetSafeInsets() : Insets{};
  *left = insets.left;
  *top = insets.top;
  *right = insets.right;
  *bottom = insets.bottom;
}

// --- Gamepad bindings ---

bool Internals_Input_GetGamepadButton(int gamepad_index, int button) {
  return Engine::input().IsGamepadButtonPressed(
      gamepad_index, static_cast<GamepadButton>(button));
}

float Internals_Input_GetGamepadAxis(int gamepad_index, int axis) {
  return Engine::input().GetGamepadAxis(gamepad_index,
                                        static_cast<GamepadAxis>(axis));
}

int Internals_Input_GetConnectedGamepadCount() {
  return Engine::input().GetConnectedGamepadCount();
}

bool Internals_Input_IsGamepadConnected(int gamepad_index) {
  return Engine::input().GetGamepadState(gamepad_index).connected;
}

MonoString* Internals_Input_GetGamepadName(int gamepad_index) {
  return mono_string_new(
      Engine::script_manager().app_domain(),
      Engine::input().GetGamepadState(gamepad_index).name.c_str());
}

void Internals_Input_Rumble(int gamepad_index, float low, float high,
                            float seconds) {
  const GamepadState& gamepad = Engine::input().GetGamepadState(gamepad_index);
  if (gamepad.connected && Engine::window()) {
    Engine::window()->RumbleGamepad(gamepad.jid, low, high, seconds);
  }
}

bool Internals_Input_CanVibrate() {
  return Engine::window() && Engine::window()->CanVibrate();
}

void Internals_Input_Vibrate(float low, float high, float seconds) {
  if (Engine::window()) {
    Engine::window()->Vibrate(low, high, seconds);
  }
}

// --- Application bindings ---

MonoString* Internals_Application_GetGameCommit() {
  return mono_string_new(Engine::script_manager().app_domain(),
                         Engine::game_source().commit.c_str());
}

MonoString* Internals_Application_GetCompatibility() {
  return mono_string_new(Engine::script_manager().app_domain(),
                         Engine::game_source().compatibility.c_str());
}

MonoString* Internals_Application_GetEngineCommit() {
  return mono_string_new_len(Engine::script_manager().app_domain(),
                             kBuildInfo.commit.data(),
                             static_cast<uint32_t>(kBuildInfo.commit.size()));
}

// --- Discord bindings ---

void Internals_Discord_Show(MonoString* details, MonoString* state,
                            MonoString* large_image, MonoString* large_text,
                            MonoString* small_image, MonoString* small_text,
                            int64_t since, int players, int most) {
  if (Engine::discord_rpc().BelongsToGame()) {
    Engine::discord_rpc().Show({.details = ReadString(details),
                                .state = ReadString(state),
                                .large_image = ReadString(large_image),
                                .large_text = ReadString(large_text),
                                .small_image = ReadString(small_image),
                                .small_text = ReadString(small_text),
                                .since = since,
                                .players = players,
                                .most_players = most});
  }
}

void Internals_Discord_Clear() {
  if (Engine::discord_rpc().BelongsToGame()) {
    Engine::discord_rpc().Clear();
  }
}

// --- Developer tools bindings ---

bool Internals_DeveloperTools_GetConsoleAllowed() {
  return Engine::developer_tools().console;
}

void Internals_DeveloperTools_SetConsoleAllowed(bool allowed) {
  Engine::developer_tools().console = allowed;
}

bool Internals_DeveloperTools_GetProfilerAllowed() {
  return Engine::developer_tools().profiler;
}

void Internals_DeveloperTools_SetProfilerAllowed(bool allowed) {
  Engine::developer_tools().profiler = allowed;
}

void Internals_Profiler_Begin(MonoString* name) {
  if (Engine::profiler().recording()) {
    Engine::profiler().Begin(ReadString(name));
  }
}

void Internals_Profiler_End() {
  Engine::profiler().EndInner();
}

// --- Entity tag bindings ---

bool Internals_Entity_HasTag(uint64_t scene_ptr, uint64_t entity_id,
                             MonoString* tag) {
  if (scene_ptr == 0) {
    return false;
  }
  Scene* scene = reinterpret_cast<Scene*>(scene_ptr);
  entt::entity handle = static_cast<entt::entity>(entity_id);
  if (!scene->HasComponent<TagComponent>(handle)) {
    return false;
  }
  char* cstr = mono_string_to_utf8(tag);
  bool result = scene->GetComponent<TagComponent>(handle).HasTag(cstr);
  mono_free(cstr);
  return result;
}

void Internals_Entity_AddTag(uint64_t scene_ptr, uint64_t entity_id,
                             MonoString* tag) {
  if (scene_ptr == 0) {
    return;
  }
  Scene* scene = reinterpret_cast<Scene*>(scene_ptr);
  entt::entity handle = static_cast<entt::entity>(entity_id);
  if (!scene->HasComponent<TagComponent>(handle)) {
    return;
  }
  char* cstr = mono_string_to_utf8(tag);
  scene->GetComponent<TagComponent>(handle).AddTag(cstr);
  mono_free(cstr);
}

void Internals_Entity_RemoveTag(uint64_t scene_ptr, uint64_t entity_id,
                                MonoString* tag) {
  if (scene_ptr == 0) {
    return;
  }
  Scene* scene = reinterpret_cast<Scene*>(scene_ptr);
  entt::entity handle = static_cast<entt::entity>(entity_id);
  if (!scene->HasComponent<TagComponent>(handle)) {
    return;
  }
  char* cstr = mono_string_to_utf8(tag);
  scene->GetComponent<TagComponent>(handle).RemoveTag(cstr);
  mono_free(cstr);
}

MonoString* Internals_TagComponent_GetName(uint64_t scene_ptr,
                                           uint64_t entity_id) {
  if (scene_ptr == 0) {
    return mono_string_new(Engine::script_manager().app_domain(), "");
  }
  Scene* scene = reinterpret_cast<Scene*>(scene_ptr);
  entt::entity handle = static_cast<entt::entity>(entity_id);
  if (!scene->HasComponent<TagComponent>(handle)) {
    return mono_string_new(Engine::script_manager().app_domain(), "");
  }
  return mono_string_new(Engine::script_manager().app_domain(),
                         scene->GetComponent<TagComponent>(handle).name.c_str());
}

void Internals_TagComponent_SetName(uint64_t scene_ptr, uint64_t entity_id,
                                    MonoString* v) {
  if (scene_ptr == 0) {
    return;
  }
  Scene* scene = reinterpret_cast<Scene*>(scene_ptr);
  entt::entity handle = static_cast<entt::entity>(entity_id);
  if (!scene->HasComponent<TagComponent>(handle)) {
    return;
  }
  char* cstr = mono_string_to_utf8(v);
  scene->GetComponent<TagComponent>(handle).name = cstr;
  mono_free(cstr);
}

MonoArray* Internals_Scene_FindEntitiesByTag(uint64_t scene_ptr,
                                             MonoString* tag) {
  if (scene_ptr == 0) {
    return nullptr;
  }
  Scene* scene = reinterpret_cast<Scene*>(scene_ptr);
  char* cstr = mono_string_to_utf8(tag);
  auto entities = scene->FindEntitiesByTag(cstr);
  mono_free(cstr);

  MonoClass* entity_class = Engine::script_manager().entity_class();
  MonoArray* arr = mono_array_new(Engine::script_manager().app_domain(),
                                  entity_class, entities.size());
  for (size_t i = 0; i < entities.size(); i++) {
    MonoObject* obj =
        Engine::script_manager().CreateCSharpEntity(scene, entities[i]);
    mono_array_setref(arr, i, obj);
  }
  return arr;
}

MonoString* Internals_Scene_GetSkybox(uint64_t scene_ptr) {
  std::string text;
  if (scene_ptr != 0) {
    AssetHandle handle = reinterpret_cast<Scene*>(scene_ptr)->GetSkyboxAsset();
    text = handle.IsValid() ? handle.ToString() : "";
  }
  return mono_string_new(Engine::script_manager().app_domain(), text.c_str());
}

void Internals_Scene_SetSkybox(uint64_t scene_ptr, MonoString* v) {
  if (scene_ptr == 0) {
    return;
  }
  char* cstr = mono_string_to_utf8(v);
  std::string text(cstr);
  mono_free(cstr);
  AssetHandle handle = text.empty() ? AssetHandle{}
                                    : AssetHandle::FromString(text);
  Scene* scene = reinterpret_cast<Scene*>(scene_ptr);
  if (scene->GetSkyboxAsset() != handle) {
    scene->SetSkyboxAsset(handle);
  }
}

// The numbers of a scene's fog by the index SceneFog.cs passes.
static float* SceneFogNumber(uint64_t scene_ptr, int index) {
  if (scene_ptr == 0) {
    return nullptr;
  }
  SceneFog& fog = reinterpret_cast<Scene*>(scene_ptr)->GetFog();
  float* numbers[] = {&fog.density,    &fog.height,         &fog.softness,
                      &fog.noise_size, &fog.noise_strength, &fog.max_opacity};
  return index >= 0 && index < static_cast<int>(std::size(numbers))
             ? numbers[index]
             : nullptr;
}

// 0 is its color, 1 its drift.
static glm::vec3* SceneFogVector(uint64_t scene_ptr, int index) {
  if (scene_ptr == 0) {
    return nullptr;
  }
  SceneFog& fog = reinterpret_cast<Scene*>(scene_ptr)->GetFog();
  return index == 0 ? &fog.color : &fog.drift;
}

static void ReadVector(const glm::vec3* from, float* x, float* y, float* z) {
  const glm::vec3 value = from ? *from : glm::vec3(0.0f);
  *x = value.x;
  *y = value.y;
  *z = value.z;
}

float Internals_Scene_GetFogNumber(uint64_t scene_ptr, int index) {
  const float* number = SceneFogNumber(scene_ptr, index);
  return number ? *number : 0.0f;
}

void Internals_Scene_SetFogNumber(uint64_t scene_ptr, int index, float v) {
  if (float* number = SceneFogNumber(scene_ptr, index)) {
    *number = v;
  }
}

void Internals_Scene_GetFogVector(uint64_t scene_ptr, int index, float* x,
                                  float* y, float* z) {
  ReadVector(SceneFogVector(scene_ptr, index), x, y, z);
}

void Internals_Scene_SetFogVector(uint64_t scene_ptr, int index, float x,
                                  float y, float z) {
  if (glm::vec3* vector = SceneFogVector(scene_ptr, index)) {
    *vector = {x, y, z};
  }
}

// --- Entity validity ---

bool Internals_Entity_IsValid(uint64_t scene_ptr, uint64_t entity_id) {
  if (scene_ptr == 0) {
    return false;
  }
  Scene* scene = reinterpret_cast<Scene*>(scene_ptr);
  entt::entity handle = static_cast<entt::entity>(entity_id);
  return scene->IsValid(handle);
}

// --- Child entity access ---

int Internals_Entity_GetChildCount(uint64_t scene_ptr, uint64_t entity_id) {
  if (scene_ptr == 0) {
    return 0;
  }
  Scene* scene = reinterpret_cast<Scene*>(scene_ptr);
  entt::entity handle = static_cast<entt::entity>(entity_id);
  if (!scene->HasComponent<TreeComponent>(handle)) {
    return 0;
  }
  TreeComponent& tree = scene->GetComponent<TreeComponent>(handle);
  return static_cast<int>(tree.children.size());
}

MonoObject* Internals_Entity_GetChild(uint64_t scene_ptr, uint64_t entity_id,
                                      int index) {
  if (scene_ptr == 0) {
    return nullptr;
  }
  Scene* scene = reinterpret_cast<Scene*>(scene_ptr);
  entt::entity handle = static_cast<entt::entity>(entity_id);
  if (!scene->HasComponent<TreeComponent>(handle)) {
    return nullptr;
  }
  TreeComponent& tree = scene->GetComponent<TreeComponent>(handle);
  if (index < 0 || index >= static_cast<int>(tree.children.size())) {
    return nullptr;
  }
  return Engine::script_manager().CreateCSharpEntity(scene,
                                                     tree.children[index]);
}

void Internals_Entity_SetParent(uint64_t scene_ptr, uint64_t entity_id,
                               uint64_t parent_entity_id) {
  if (scene_ptr == 0) {
    return;
  }
  Scene* scene = reinterpret_cast<Scene*>(scene_ptr);
  entt::registry& registry = scene->GetRegistry();
  entt::entity child = static_cast<entt::entity>(entity_id);
  entt::entity parent = static_cast<entt::entity>(parent_entity_id);
  if (!registry.valid(child)) {
    return;
  }
  // The script side passes the null entity for no parent.
  if (parent == entt::null) {
    const auto* tree = registry.try_get<TreeComponent>(child);
    if (tree && tree->parent != entt::null) {
      scene->UnlinkEntities(tree->parent, child);
    }
    return;
  }
  // A parent that is gone is ignored, not read as "no parent".
  if (registry.valid(parent)) {
    scene->LinkEntities(parent, child);
  }
}

// --- CameraComponent bindings ---

#define GET_CAM_OR_RETURN(scene_ptr, entity_id, retval)   \
  VALIDATE_SCENE_OR_RETURN(scene_ptr, entity_id, retval); \
  if (!scene->HasComponent<CameraComponent>(handle))      \
    return retval;                                        \
  auto& cam = scene->GetComponent<CameraComponent>(handle)

int Internals_Camera_GetProjectionMode(uint64_t sp, uint64_t eid) {
  GET_CAM_OR_RETURN(sp, eid, 0);
  return static_cast<int>(cam.projection_mode);
}

void Internals_Camera_SetProjectionMode(uint64_t sp, uint64_t eid, int mode) {
  GET_CAM_OR_RETURN(sp, eid, );
  cam.projection_mode = static_cast<ProjectionMode>(mode);
  cam.view_changed = true;
}

float Internals_Camera_GetFOV(uint64_t sp, uint64_t eid) {
  GET_CAM_OR_RETURN(sp, eid, 60.0f);
  return cam.field_of_view;
}

void Internals_Camera_SetFOV(uint64_t sp, uint64_t eid, float v) {
  GET_CAM_OR_RETURN(sp, eid, );
  cam.field_of_view = v;
  cam.view_changed = true;
}

float Internals_Camera_GetOrthoSize(uint64_t sp, uint64_t eid) {
  GET_CAM_OR_RETURN(sp, eid, 5.0f);
  return cam.ortho_size;
}

void Internals_Camera_SetOrthoSize(uint64_t sp, uint64_t eid, float v) {
  GET_CAM_OR_RETURN(sp, eid, );
  cam.ortho_size = v;
  cam.view_changed = true;
}

float Internals_Camera_GetNearPlane(uint64_t sp, uint64_t eid) {
  GET_CAM_OR_RETURN(sp, eid, 0.01f);
  return cam.near_plane;
}

void Internals_Camera_SetNearPlane(uint64_t sp, uint64_t eid, float v) {
  GET_CAM_OR_RETURN(sp, eid, );
  cam.near_plane = v;
  cam.view_changed = true;
}

float Internals_Camera_GetFarPlane(uint64_t sp, uint64_t eid) {
  GET_CAM_OR_RETURN(sp, eid, 1000.0f);
  return cam.far_plane;
}

void Internals_Camera_SetFarPlane(uint64_t sp, uint64_t eid, float v) {
  GET_CAM_OR_RETURN(sp, eid, );
  cam.far_plane = v;
  cam.view_changed = true;
}

// The part of the screen the camera's view is shown in, in the pixels input
// reports.
// TOCHECK: screen points have only run headless. Check the ray under the
// cursor in the editor's game panel and in a window, also with a scene
// render resolution that differs from the window's.
static ViewArea ScreenAreaOf(const Scene& scene, const CameraComponent& cam) {
  ViewArea area = cam.AreaIn(scene.GetDisplaySize());
  area.position += scene.GetViewportOrigin();
  return area;
}

static void WriteRay(const math::Ray& ray, float* ox, float* oy, float* oz,
                     float* dx, float* dy, float* dz) {
  *ox = ray.origin.x;
  *oy = ray.origin.y;
  *oz = ray.origin.z;
  *dx = ray.direction.x;
  *dy = ray.direction.y;
  *dz = ray.direction.z;
}

// A camera's matrices from its settings and its entity's transform as of
// the last transform update. The camera component's own copies are filled by
// the camera system, which does not run headless.
struct CameraMatrices {
  glm::mat4 inv_view;
  glm::mat4 projection;
};

static CameraMatrices CurrentCameraMatrices(Scene& scene, entt::entity entity,
                                            const CameraComponent& cam) {
  CameraMatrices matrices;
  matrices.inv_view =
      CameraWorldMatrix(scene.GetComponent<TransformComponent>(entity));
  matrices.projection = cam.BuildProjection(cam.near_plane, cam.far_plane);
  return matrices;
}

bool Internals_Camera_ViewPointToRay(uint64_t sp, uint64_t eid, float u,
                                     float v, float* ox, float* oy, float* oz,
                                     float* dx, float* dy, float* dz) {
  GET_CAM_OR_RETURN(sp, eid, false);
  CameraMatrices matrices = CurrentCameraMatrices(*scene, handle, cam);
  WriteRay(math::ViewPointToRay(matrices.inv_view,
                                glm::inverse(matrices.projection), {u, v}),
           ox, oy, oz, dx, dy, dz);
  return true;
}

bool Internals_Camera_ScreenPointToRay(uint64_t sp, uint64_t eid, float x,
                                       float y, float* ox, float* oy, float* oz,
                                       float* dx, float* dy, float* dz) {
  GET_CAM_OR_RETURN(sp, eid, false);
  const ViewArea area = ScreenAreaOf(*scene, cam);
  glm::vec2 point = (glm::vec2(x, y) - area.position) / area.size;
  CameraMatrices matrices = CurrentCameraMatrices(*scene, handle, cam);
  WriteRay(math::ViewPointToRay(matrices.inv_view,
                                glm::inverse(matrices.projection), point),
           ox, oy, oz, dx, dy, dz);
  return true;
}

bool Internals_Camera_WorldToScreenPoint(uint64_t sp, uint64_t eid, float wx,
                                         float wy, float wz, float* x, float* y,
                                         float* depth) {
  GET_CAM_OR_RETURN(sp, eid, false);
  CameraMatrices matrices = CurrentCameraMatrices(*scene, handle, cam);
  glm::vec3 point = math::WorldToViewPoint(glm::inverse(matrices.inv_view),
                                           matrices.projection, {wx, wy, wz});
  const ViewArea area = ScreenAreaOf(*scene, cam);
  glm::vec2 screen = glm::vec2(point) * area.size + area.position;
  *x = screen.x;
  *y = screen.y;
  *depth = point.z;
  return true;
}

bool Internals_Camera_GetEnabled(uint64_t sp, uint64_t eid) {
  GET_CAM_OR_RETURN(sp, eid, false);
  return cam.enabled;
}

void Internals_Camera_SetEnabled(uint64_t sp, uint64_t eid, bool v) {
  GET_CAM_OR_RETURN(sp, eid, );
  cam.enabled = v;
}

void Internals_Camera_GetView(uint64_t sp, uint64_t eid, float* x, float* y,
                              float* width, float* height) {
  *x = 0.0f;
  *y = 0.0f;
  *width = 1.0f;
  *height = 1.0f;
  GET_CAM_OR_RETURN(sp, eid, );
  *x = cam.view.x;
  *y = cam.view.y;
  *width = cam.view.z;
  *height = cam.view.w;
}

void Internals_Camera_SetView(uint64_t sp, uint64_t eid, float x, float y,
                              float width, float height) {
  GET_CAM_OR_RETURN(sp, eid, );
  cam.view = {x, y, width, height};
  // At once, or this frame would still have the old proportions.
  cam.Fit(scene->GetGameViewSize());
}

float Internals_Camera_GetBgColorR(uint64_t sp, uint64_t eid) {
  GET_CAM_OR_RETURN(sp, eid, 0.0f);
  return cam.background_color.r;
}

float Internals_Camera_GetBgColorG(uint64_t sp, uint64_t eid) {
  GET_CAM_OR_RETURN(sp, eid, 0.0f);
  return cam.background_color.g;
}

float Internals_Camera_GetBgColorB(uint64_t sp, uint64_t eid) {
  GET_CAM_OR_RETURN(sp, eid, 0.0f);
  return cam.background_color.b;
}

float Internals_Camera_GetBgColorA(uint64_t sp, uint64_t eid) {
  GET_CAM_OR_RETURN(sp, eid, 1.0f);
  return cam.background_color.a;
}

void Internals_Camera_SetBgColorR(uint64_t sp, uint64_t eid, float v) {
  GET_CAM_OR_RETURN(sp, eid, );
  cam.background_color.r = v;
}

void Internals_Camera_SetBgColorG(uint64_t sp, uint64_t eid, float v) {
  GET_CAM_OR_RETURN(sp, eid, );
  cam.background_color.g = v;
}

void Internals_Camera_SetBgColorB(uint64_t sp, uint64_t eid, float v) {
  GET_CAM_OR_RETURN(sp, eid, );
  cam.background_color.b = v;
}

void Internals_Camera_SetBgColorA(uint64_t sp, uint64_t eid, float v) {
  GET_CAM_OR_RETURN(sp, eid, );
  cam.background_color.a = v;
}

#undef GET_CAM_OR_RETURN

// --- SpriteRendererComponent bindings ---

#define GET_SPRITE_RENDERER_OR_RETURN(scene_ptr, entity_id, retval) \
  VALIDATE_SCENE_OR_RETURN(scene_ptr, entity_id, retval);           \
  if (!scene->HasComponent<SpriteRendererComponent>(handle))        \
    return retval;                                                  \
  auto& spr_r = scene->GetComponent<SpriteRendererComponent>(handle)

bool Internals_SpriteRenderer_GetFlipX(uint64_t sp, uint64_t eid) {
  GET_SPRITE_RENDERER_OR_RETURN(sp, eid, false);
  return spr_r.flip_x_;
}

void Internals_SpriteRenderer_SetFlipX(uint64_t sp, uint64_t eid, bool v) {
  GET_SPRITE_RENDERER_OR_RETURN(sp, eid, );
  spr_r.flip_x_ = v;
}

bool Internals_SpriteRenderer_GetFlipY(uint64_t sp, uint64_t eid) {
  GET_SPRITE_RENDERER_OR_RETURN(sp, eid, false);
  return spr_r.flip_y_;
}

void Internals_SpriteRenderer_SetFlipY(uint64_t sp, uint64_t eid, bool v) {
  GET_SPRITE_RENDERER_OR_RETURN(sp, eid, );
  spr_r.flip_y_ = v;
}

float Internals_SpriteRenderer_GetTintR(uint64_t sp, uint64_t eid) {
  GET_SPRITE_RENDERER_OR_RETURN(sp, eid, 1.0f);
  return spr_r.tint_.r;
}

float Internals_SpriteRenderer_GetTintG(uint64_t sp, uint64_t eid) {
  GET_SPRITE_RENDERER_OR_RETURN(sp, eid, 1.0f);
  return spr_r.tint_.g;
}

float Internals_SpriteRenderer_GetTintB(uint64_t sp, uint64_t eid) {
  GET_SPRITE_RENDERER_OR_RETURN(sp, eid, 1.0f);
  return spr_r.tint_.b;
}

float Internals_SpriteRenderer_GetTintA(uint64_t sp, uint64_t eid) {
  GET_SPRITE_RENDERER_OR_RETURN(sp, eid, 1.0f);
  return spr_r.tint_.a;
}

void Internals_SpriteRenderer_SetTintR(uint64_t sp, uint64_t eid, float v) {
  GET_SPRITE_RENDERER_OR_RETURN(sp, eid, );
  spr_r.tint_.r = v;
}

void Internals_SpriteRenderer_SetTintG(uint64_t sp, uint64_t eid, float v) {
  GET_SPRITE_RENDERER_OR_RETURN(sp, eid, );
  spr_r.tint_.g = v;
}

void Internals_SpriteRenderer_SetTintB(uint64_t sp, uint64_t eid, float v) {
  GET_SPRITE_RENDERER_OR_RETURN(sp, eid, );
  spr_r.tint_.b = v;
}

void Internals_SpriteRenderer_SetTintA(uint64_t sp, uint64_t eid, float v) {
  GET_SPRITE_RENDERER_OR_RETURN(sp, eid, );
  spr_r.tint_.a = v;
}

int Internals_SpriteRenderer_GetSortLayer(uint64_t sp, uint64_t eid) {
  GET_SPRITE_RENDERER_OR_RETURN(sp, eid, 0);
  return spr_r.sort_layer_;
}

void Internals_SpriteRenderer_SetSortLayer(uint64_t sp, uint64_t eid, int v) {
  GET_SPRITE_RENDERER_OR_RETURN(sp, eid, );
  spr_r.sort_layer_ = static_cast<uint8_t>(std::clamp(v, 0, 255));
}

#undef GET_SPRITE_RENDERER_OR_RETURN

// --- BillboardRendererComponent bindings ---

// --- ParticleEmitterComponent and Particles bindings ---
#define GET_PARTICLE_COMPONENT_OR_RETURN(sp, eid, retval)     \
  VALIDATE_SCENE_OR_RETURN(sp, eid, retval);                  \
  if (!scene->HasComponent<ParticleEmitterComponent>(handle)) \
    return retval;                                            \
  auto& pc = scene->GetComponent<ParticleEmitterComponent>(handle)

// The simulation behind an entity's component. Created on first use, so a
// script can drive an emitter in the same frame it added the component.
static ParticleEmitter* GetParticleEmitter(uint64_t scene_ptr,
                                           uint64_t entity_id) {
  if (scene_ptr == 0) {
    return nullptr;
  }
  Scene* scene = reinterpret_cast<Scene*>(scene_ptr);
  auto* system = scene->GetSystem<ParticleSystem>();
  if (!system) {
    return nullptr;
  }
  return system->GetEmitter(*scene, static_cast<entt::entity>(entity_id));
}

static ParticleEmitParams MakeEmitParams(int count, bool has_position, float px,
                                         float py, float pz, bool has_direction,
                                         float dx, float dy, float dz, float vx,
                                         float vy, float vz, float size_scale,
                                         float speed_scale,
                                         float lifetime_scale, float r, float g,
                                         float b, float a) {
  ParticleEmitParams params;
  params.count = count > 0 ? static_cast<uint32_t>(count) : 0;
  if (has_position) {
    params.position = glm::vec3(px, py, pz);
  }
  if (has_direction) {
    params.direction = glm::vec3(dx, dy, dz);
  }
  params.velocity = {vx, vy, vz};
  params.size_scale = size_scale;
  params.speed_scale = speed_scale;
  params.lifetime_scale = lifetime_scale;
  params.color = {r, g, b, a};
  return params;
}

void Internals_ParticleEmitter_Play(uint64_t sp, uint64_t eid) {
  if (ParticleEmitter* emitter = GetParticleEmitter(sp, eid)) {
    emitter->Play();
  }
}

void Internals_ParticleEmitter_Pause(uint64_t sp, uint64_t eid) {
  if (ParticleEmitter* emitter = GetParticleEmitter(sp, eid)) {
    emitter->Pause();
  }
}

void Internals_ParticleEmitter_Stop(uint64_t sp, uint64_t eid, bool clear) {
  if (ParticleEmitter* emitter = GetParticleEmitter(sp, eid)) {
    emitter->Stop(clear);
  }
}

void Internals_ParticleEmitter_Clear(uint64_t sp, uint64_t eid) {
  if (ParticleEmitter* emitter = GetParticleEmitter(sp, eid)) {
    emitter->Clear();
  }
}

void Internals_ParticleEmitter_Restart(uint64_t sp, uint64_t eid) {
  if (ParticleEmitter* emitter = GetParticleEmitter(sp, eid)) {
    emitter->Restart();
  }
}

void Internals_ParticleEmitter_Emit(uint64_t sp, uint64_t eid, int count,
                                    bool has_position, float px, float py,
                                    float pz, bool has_direction, float dx,
                                    float dy, float dz, float vx, float vy,
                                    float vz, float size_scale,
                                    float speed_scale, float lifetime_scale,
                                    float r, float g, float b, float a) {
  if (ParticleEmitter* emitter = GetParticleEmitter(sp, eid)) {
    emitter->Emit(MakeEmitParams(count, has_position, px, py, pz, has_direction,
                                 dx, dy, dz, vx, vy, vz, size_scale,
                                 speed_scale, lifetime_scale, r, g, b, a));
  }
}

bool Internals_ParticleEmitter_GetIsEmitting(uint64_t sp, uint64_t eid) {
  ParticleEmitter* emitter = GetParticleEmitter(sp, eid);
  return emitter && emitter->IsEmitting();
}

bool Internals_ParticleEmitter_GetIsPaused(uint64_t sp, uint64_t eid) {
  ParticleEmitter* emitter = GetParticleEmitter(sp, eid);
  return emitter && emitter->IsPaused();
}

bool Internals_ParticleEmitter_GetIsAlive(uint64_t sp, uint64_t eid) {
  ParticleEmitter* emitter = GetParticleEmitter(sp, eid);
  return emitter && emitter->IsAlive();
}

int Internals_ParticleEmitter_GetParticleCount(uint64_t sp, uint64_t eid) {
  ParticleEmitter* emitter = GetParticleEmitter(sp, eid);
  return emitter ? static_cast<int>(emitter->GetParticleCount(true)) : 0;
}

MonoString* Internals_ParticleEmitter_GetEffect(uint64_t sp, uint64_t eid) {
  GET_PARTICLE_COMPONENT_OR_RETURN(
      sp, eid, mono_string_new(Engine::script_manager().app_domain(), ""));
  std::string text = pc.effect.IsValid() ? pc.effect.ToString() : "";
  return mono_string_new(Engine::script_manager().app_domain(), text.c_str());
}

void Internals_ParticleEmitter_SetEffect(uint64_t sp, uint64_t eid,
                                         MonoString* v) {
  GET_PARTICLE_COMPONENT_OR_RETURN(sp, eid, );
  char* cstr = mono_string_to_utf8(v);
  std::string handle_str(cstr);
  mono_free(cstr);
  pc.effect =
      handle_str.empty() ? AssetHandle{} : AssetHandle::FromString(handle_str);
}

bool Internals_ParticleEmitter_GetPlayOnStart(uint64_t sp, uint64_t eid) {
  GET_PARTICLE_COMPONENT_OR_RETURN(sp, eid, false);
  return pc.play_on_start;
}

void Internals_ParticleEmitter_SetPlayOnStart(uint64_t sp, uint64_t eid,
                                              bool v) {
  GET_PARTICLE_COMPONENT_OR_RETURN(sp, eid, );
  pc.play_on_start = v;
}

float Internals_ParticleEmitter_GetRateScale(uint64_t sp, uint64_t eid) {
  GET_PARTICLE_COMPONENT_OR_RETURN(sp, eid, 1.0f);
  return pc.rate_scale;
}

void Internals_ParticleEmitter_SetRateScale(uint64_t sp, uint64_t eid,
                                            float v) {
  GET_PARTICLE_COMPONENT_OR_RETURN(sp, eid, );
  pc.rate_scale = v;
}

float Internals_ParticleEmitter_GetTintR(uint64_t sp, uint64_t eid) {
  GET_PARTICLE_COMPONENT_OR_RETURN(sp, eid, 1.0f);
  return pc.tint.r;
}

float Internals_ParticleEmitter_GetTintG(uint64_t sp, uint64_t eid) {
  GET_PARTICLE_COMPONENT_OR_RETURN(sp, eid, 1.0f);
  return pc.tint.g;
}

float Internals_ParticleEmitter_GetTintB(uint64_t sp, uint64_t eid) {
  GET_PARTICLE_COMPONENT_OR_RETURN(sp, eid, 1.0f);
  return pc.tint.b;
}

float Internals_ParticleEmitter_GetTintA(uint64_t sp, uint64_t eid) {
  GET_PARTICLE_COMPONENT_OR_RETURN(sp, eid, 1.0f);
  return pc.tint.a;
}

void Internals_ParticleEmitter_SetTint(uint64_t sp, uint64_t eid, float r,
                                       float g, float b, float a) {
  GET_PARTICLE_COMPONENT_OR_RETURN(sp, eid, );
  pc.tint = {r, g, b, a};
}

// One-shots go to the given scene's pool, or the active scene's when the
// script passed none.
// --- Mesh renderer bindings ---
// One set serves MeshRendererComponent and SkinnedMeshRendererComponent,
// whichever the entity has.

template <typename F>
static bool WithMeshRenderer(uint64_t scene_ptr, uint64_t entity_id, F&& fn) {
  if (scene_ptr == 0) {
    return false;
  }
  Scene* scene = reinterpret_cast<Scene*>(scene_ptr);
  entt::entity handle = static_cast<entt::entity>(entity_id);
  entt::registry& registry = scene->GetRegistry();
  if (!registry.valid(handle)) {
    return false;
  }
  if (auto* mesh = registry.try_get<MeshRendererComponent>(handle)) {
    fn(*mesh);
    return true;
  }
  if (auto* skinned = registry.try_get<SkinnedMeshRendererComponent>(handle)) {
    fn(*skinned);
    return true;
  }
  return false;
}

// The instance a script edits. Its base is the renderer's own material until
// the renderer settles which material actually draws.
template <typename T>
static MaterialInstance& ScriptMaterialInstance(T& mr) {
  bool is_new = mr.material_instance == nullptr;
  MaterialInstance& instance = EnsureMaterialInstance(mr);
  if (is_new) {
    instance.SetBaseMaterial(mr.material_handle);
  }
  return instance;
}

bool Internals_MeshRenderer_GetEnabled(uint64_t sp, uint64_t eid) {
  bool enabled = false;
  WithMeshRenderer(sp, eid, [&](auto& mr) { enabled = mr.enable_rendering; });
  return enabled;
}

void Internals_MeshRenderer_SetEnabled(uint64_t sp, uint64_t eid, bool v) {
  WithMeshRenderer(sp, eid, [&](auto& mr) { mr.enable_rendering = v; });
}

bool Internals_MeshRenderer_GetShadows(uint64_t sp, uint64_t eid) {
  bool shadows = false;
  WithMeshRenderer(sp, eid, [&](auto& mr) { shadows = mr.receive_shadows; });
  return shadows;
}

void Internals_MeshRenderer_SetShadows(uint64_t sp, uint64_t eid, bool v) {
  WithMeshRenderer(sp, eid, [&](auto& mr) { mr.receive_shadows = v; });
}

// Per-entity vec4 overrides, by the index MeshRendererBase passes.
enum class MeshRendererOverride { kTint = 0, kShaderParams = 1 };

static const char* OverrideName(int property) {
  switch (static_cast<MeshRendererOverride>(property)) {
    case MeshRendererOverride::kTint:
      return "color_tint";
    case MeshRendererOverride::kShaderParams:
      return "shader_params";
  }
  return nullptr;
}

// The effective value: the entity's override, else its material's.
void Internals_MeshRenderer_GetOverride(uint64_t sp, uint64_t eid, int property,
                                        float* x, float* y, float* z,
                                        float* w) {
  bool is_tint = static_cast<MeshRendererOverride>(property) ==
                 MeshRendererOverride::kTint;
  glm::vec4 value(is_tint ? 1.0f : 0.0f);
  WithMeshRenderer(sp, eid, [&](auto& mr) {
    MaterialInstance& instance = ScriptMaterialInstance(mr);
    value = is_tint ? instance.GetColorTint() : instance.GetShaderParams();
  });
  *x = value.x;
  *y = value.y;
  *z = value.z;
  *w = value.w;
}

// Written to the entity's own instance. The shared material is never
// touched, so other entities using it keep their look.
void Internals_MeshRenderer_SetOverride(uint64_t sp, uint64_t eid, int property,
                                        float x, float y, float z, float w) {
  const char* name = OverrideName(property);
  if (!name) {
    return;
  }
  WithMeshRenderer(sp, eid, [&](auto& mr) {
    ScriptMaterialInstance(mr).SetOverride(name, glm::vec4(x, y, z, w));
  });
}

void Internals_MeshRenderer_ClearOverride(uint64_t sp, uint64_t eid,
                                          int property) {
  const char* name = OverrideName(property);
  if (!name) {
    return;
  }
  WithMeshRenderer(sp, eid, [&](auto& mr) {
    if (mr.material_instance) {
      mr.material_instance->ClearOverride(name);
    }
  });
}

// An empty handle goes back to the material of the mesh.
void Internals_MeshRenderer_SetMaterial(uint64_t sp, uint64_t eid,
                                        MonoString* handle_str) {
  char* cstr = mono_string_to_utf8(handle_str);
  AssetHandle material = AssetHandle::FromString(cstr);
  mono_free(cstr);
  WithMeshRenderer(sp, eid, [&](auto& mr) { mr.material_handle = material; });
}

int Internals_MeshRenderer_GetMeshIndex(uint64_t sp, uint64_t eid) {
  VALIDATE_SCENE_OR_RETURN(sp, eid, -1);
  auto* mr = scene->GetRegistry().try_get<MeshRendererComponent>(handle);
  return mr ? mr->mesh_index : -1;
}

void Internals_MeshRenderer_SetMesh(uint64_t sp, uint64_t eid,
                                    MonoString* handle_str, int mesh_index,
                                    bool keep_material) {
  VALIDATE_SCENE_OR_RETURN(sp, eid, );
  auto* mr = scene->GetRegistry().try_get<MeshRendererComponent>(handle);
  if (!mr) {
    return;
  }
  char* cstr = mono_string_to_utf8(handle_str);
  mr->model_handle = AssetHandle::FromString(cstr);
  mono_free(cstr);
  mr->mesh_index = mesh_index;
  if (!keep_material) {
    // Invalid means the renderer draws with the new mesh's own material.
    mr->material_handle = {};
  }
  scene->RequestAsset(mr->model_handle);
}

// --- Model node bindings ---

// Position, Euler rotation in degrees, forward and up of a transform, into
// an array of 12 floats.
// Run headless on real models: a node of a model, the same node on an entity
// drawing one of its meshes, and a bone of a rig while its animation plays.
static bool WritePose(const glm::mat4& transform, MonoArray* pose) {
  if (!pose || mono_array_length(pose) < 12) {
    return false;
  }
  float* out = mono_array_addr(pose, float, 0);
  glm::vec3 position = glm::vec3(transform[3]);
  glm::vec3 rotation = math::MatrixToEuler(transform);
  glm::vec3 forward = glm::normalize(glm::vec3(transform[2]));
  glm::vec3 up = glm::normalize(glm::vec3(transform[1]));
  const glm::vec3 values[] = {position, rotation, forward, up};
  for (const glm::vec3& value : values) {
    *out++ = value.x;
    *out++ = value.y;
    *out++ = value.z;
  }
  return true;
}

bool Internals_Model_GetNodePose(MonoString* handle_str, MonoString* name,
                                 int relative_to_mesh, MonoArray* pose) {
  if (!handle_str || !name) {
    return false;
  }
  char* chandle = mono_string_to_utf8(handle_str);
  AssetHandle handle = AssetHandle::FromString(chandle);
  mono_free(chandle);
  char* cname = mono_string_to_utf8(name);
  std::string node_name = cname;
  mono_free(cname);

  auto model = Engine::asset_manager().GetOrStartLoad<Model>(handle);
  glm::mat4 transform;
  if (!model ||
      !FindModelNodeTransform(*model, node_name, relative_to_mesh, transform)) {
    return false;
  }
  return WritePose(transform, pose);
}

bool Internals_Entity_GetModelNodePose(uint64_t sp, uint64_t eid,
                                       MonoString* name, MonoArray* pose) {
  VALIDATE_SCENE_OR_RETURN(sp, eid, false);
  if (!name) {
    return false;
  }
  char* cname = mono_string_to_utf8(name);
  std::string node_name = cname;
  mono_free(cname);

  auto model = Engine::asset_manager().GetOrStartLoad<Model>(
      GetEntityModel(*scene, handle));
  glm::mat4 transform;
  if (!model ||
      !FindEntityNodeTransform(*scene, handle, *model, node_name, transform)) {
    return false;
  }
  return WritePose(transform, pose);
}

// --- Line renderer bindings ---

#define GET_FOG_VOLUME_OR_RETURN(scene_ptr, entity_id, retval) \
  VALIDATE_SCENE_OR_RETURN(scene_ptr, entity_id, retval);      \
  if (!scene->HasComponent<FogVolumeComponent>(handle))        \
    return retval;                                             \
  auto& volume = scene->GetComponent<FogVolumeComponent>(handle)

bool Internals_FogVolume_GetEnabled(uint64_t sp, uint64_t eid) {
  GET_FOG_VOLUME_OR_RETURN(sp, eid, false);
  return volume.enabled;
}

void Internals_FogVolume_SetEnabled(uint64_t sp, uint64_t eid, bool v) {
  GET_FOG_VOLUME_OR_RETURN(sp, eid, );
  volume.enabled = v;
}

// 0 is its density, 1 how soft its edges are.
float Internals_FogVolume_GetNumber(uint64_t sp, uint64_t eid, int index) {
  GET_FOG_VOLUME_OR_RETURN(sp, eid, 0.0f);
  return index == 0 ? volume.density : volume.edge_softness;
}

void Internals_FogVolume_SetNumber(uint64_t sp, uint64_t eid, int index,
                                   float v) {
  GET_FOG_VOLUME_OR_RETURN(sp, eid, );
  (index == 0 ? volume.density : volume.edge_softness) = v;
}

// 0 is its size, 1 its color.
void Internals_FogVolume_GetVector(uint64_t sp, uint64_t eid, int index,
                                   float* x, float* y, float* z) {
  ReadVector(nullptr, x, y, z);
  GET_FOG_VOLUME_OR_RETURN(sp, eid, );
  ReadVector(index == 0 ? &volume.size : &volume.color, x, y, z);
}

void Internals_FogVolume_SetVector(uint64_t sp, uint64_t eid, int index,
                                   float x, float y, float z) {
  GET_FOG_VOLUME_OR_RETURN(sp, eid, );
  (index == 0 ? volume.size : volume.color) = {x, y, z};
}

#define GET_LINE_OR_RETURN(sp, eid, retval)                \
  VALIDATE_SCENE_OR_RETURN(sp, eid, retval);               \
  if (!scene->HasComponent<LineRendererComponent>(handle)) \
    return retval;                                         \
  auto& line = scene->GetComponent<LineRendererComponent>(handle)

// The bool settings by the index LineRendererComponent.cs passes.
static bool* LineRendererFlag(LineRendererComponent& line, int flag) {
  switch (flag) {
    case 0:
      return &line.enabled;
    case 1:
      return &line.world_space;
    case 2:
      return &line.loop;
    default:
      return nullptr;
  }
}

bool Internals_LineRenderer_GetFlag(uint64_t sp, uint64_t eid, int flag) {
  GET_LINE_OR_RETURN(sp, eid, false);
  bool* value = LineRendererFlag(line, flag);
  return value && *value;
}

void Internals_LineRenderer_SetFlag(uint64_t sp, uint64_t eid, int flag,
                                    bool v) {
  GET_LINE_OR_RETURN(sp, eid, );
  if (bool* value = LineRendererFlag(line, flag)) {
    *value = v;
  }
}

float Internals_LineRenderer_GetWidth(uint64_t sp, uint64_t eid) {
  GET_LINE_OR_RETURN(sp, eid, 0.0f);
  return line.width;
}

void Internals_LineRenderer_SetWidth(uint64_t sp, uint64_t eid, float v) {
  GET_LINE_OR_RETURN(sp, eid, );
  line.width = v;
}

float Internals_LineRenderer_GetGlow(uint64_t sp, uint64_t eid) {
  GET_LINE_OR_RETURN(sp, eid, 0.0f);
  return line.glow;
}

void Internals_LineRenderer_SetGlow(uint64_t sp, uint64_t eid, float v) {
  GET_LINE_OR_RETURN(sp, eid, );
  line.glow = glm::clamp(v, 0.0f, 1.0f);
}

void Internals_LineRenderer_SetTint(uint64_t sp, uint64_t eid, float r, float g,
                                    float b, float a) {
  GET_LINE_OR_RETURN(sp, eid, );
  line.tint = {r, g, b, a};
}

int Internals_LineRenderer_GetPointCount(uint64_t sp, uint64_t eid) {
  GET_LINE_OR_RETURN(sp, eid, 0);
  return static_cast<int>(line.points.size());
}

void Internals_LineRenderer_GetPoint(uint64_t sp, uint64_t eid, int index,
                                     float* x, float* y, float* z) {
  *x = 0.0f;
  *y = 0.0f;
  *z = 0.0f;
  GET_LINE_OR_RETURN(sp, eid, );
  if (index < 0 || index >= static_cast<int>(line.points.size())) {
    return;
  }
  *x = line.points[index].x;
  *y = line.points[index].y;
  *z = line.points[index].z;
}

void Internals_LineRenderer_SetPoint(uint64_t sp, uint64_t eid, int index,
                                     float x, float y, float z) {
  GET_LINE_OR_RETURN(sp, eid, );
  if (index < 0 || index >= static_cast<int>(line.points.size())) {
    return;
  }
  line.points[index] = {x, y, z};
}

// All points in one call: x, y, z per point.
void Internals_LineRenderer_SetPoints(uint64_t sp, uint64_t eid,
                                      MonoArray* xyz) {
  GET_LINE_OR_RETURN(sp, eid, );
  size_t count = xyz ? mono_array_length(xyz) / 3 : 0;
  line.points.resize(count);
  for (size_t i = 0; i < count; i++) {
    line.points[i] = {mono_array_get(xyz, float, i * 3),
                      mono_array_get(xyz, float, i * 3 + 1),
                      mono_array_get(xyz, float, i * 3 + 2)};
  }
}

static ParticleSystem* GetParticleSystem(uint64_t scene_ptr) {
  Scene* scene = scene_ptr != 0 ? reinterpret_cast<Scene*>(scene_ptr)
                                : Engine::scene_manager().GetActiveScene();
  return scene ? scene->GetSystem<ParticleSystem>() : nullptr;
}

// A trail handle crosses to C# as one number: index low, generation high.
static uint64_t PackTrail(TrailHandle handle) {
  return static_cast<uint64_t>(handle.index) |
         (static_cast<uint64_t>(handle.generation) << 32);
}

static TrailHandle UnpackTrail(uint64_t packed) {
  return {static_cast<uint32_t>(packed & 0xFFFFFFFFu),
          static_cast<uint32_t>(packed >> 32)};
}

// TOCHECK: the calls below have run headless, where nothing draws.
uint64_t Internals_Trails_Begin(uint64_t sp, MonoString* handle_str,
                                float width, float r, float g, float b,
                                float a) {
  ParticleSystem* system = GetParticleSystem(sp);
  if (!system || !handle_str) {
    return PackTrail({});
  }
  char* cstr = mono_string_to_utf8(handle_str);
  AssetHandle effect = AssetHandle::FromString(cstr);
  mono_free(cstr);
  return PackTrail(system->BeginTrail(effect, width, {r, g, b, a}));
}

void Internals_Trails_Append(uint64_t sp, uint64_t trail, float x, float y,
                             float z) {
  if (ParticleSystem* system = GetParticleSystem(sp)) {
    system->trails().Append(UnpackTrail(trail), {x, y, z});
  }
}

void Internals_Trails_Stop(uint64_t sp, uint64_t trail) {
  if (ParticleSystem* system = GetParticleSystem(sp)) {
    system->trails().Stop(UnpackTrail(trail));
  }
}

void Internals_Trails_Clear(uint64_t sp, uint64_t trail) {
  if (ParticleSystem* system = GetParticleSystem(sp)) {
    system->trails().Clear(UnpackTrail(trail));
  }
}

bool Internals_Trails_IsAlive(uint64_t sp, uint64_t trail) {
  ParticleSystem* system = GetParticleSystem(sp);
  return system && system->trails().IsAlive(UnpackTrail(trail));
}

int Internals_Trails_GetCount(uint64_t sp) {
  ParticleSystem* system = GetParticleSystem(sp);
  return system ? static_cast<int>(system->trails().live_count()) : 0;
}

void Internals_Particles_PlayAt(uint64_t sp, MonoString* handle_str, float px,
                                float py, float pz, float dx, float dy,
                                float dz) {
  char* cstr = mono_string_to_utf8(handle_str);
  AssetHandle effect = AssetHandle::FromString(cstr);
  mono_free(cstr);
  if (ParticleSystem* system = GetParticleSystem(sp)) {
    system->PlayAt(effect, {px, py, pz}, {dx, dy, dz});
  }
}

void Internals_Particles_EmitAt(uint64_t sp, MonoString* handle_str, int count,
                                float px, float py, float pz,
                                bool has_direction, float dx, float dy,
                                float dz, float vx, float vy, float vz,
                                float size_scale, float speed_scale,
                                float lifetime_scale, float r, float g, float b,
                                float a) {
  char* cstr = mono_string_to_utf8(handle_str);
  AssetHandle effect = AssetHandle::FromString(cstr);
  mono_free(cstr);
  if (ParticleSystem* system = GetParticleSystem(sp)) {
    system->EmitAt(
        effect, MakeEmitParams(count, true, px, py, pz, has_direction, dx, dy,
                               dz, vx, vy, vz, size_scale, speed_scale,
                               lifetime_scale, r, g, b, a));
  }
}

int64_t Internals_Particles_GetDropCount(uint64_t sp, int kind) {
  ParticleSystem* system = GetParticleSystem(sp);
  if (!system) {
    return 0;
  }
  const ParticleDropStats& stats = system->GetDropStats();
  switch (kind) {
    case 0:
      return static_cast<int64_t>(stats.particles);
    case 1:
      return static_cast<int64_t>(stats.sequences);
    case 2:
      return static_cast<int64_t>(stats.events);
    default:
      return 0;
  }
}

void Internals_Particles_ResetDropStats(uint64_t sp) {
  if (ParticleSystem* system = GetParticleSystem(sp)) {
    system->ResetDropStats();
  }
}

#define GET_BILLBOARD_OR_RETURN(sp, eid, retval)                \
  VALIDATE_SCENE_OR_RETURN(sp, eid, retval);                    \
  if (!scene->HasComponent<BillboardRendererComponent>(handle)) \
    return retval;                                              \
  auto& bb = scene->GetComponent<BillboardRendererComponent>(handle)

float Internals_BillboardRenderer_GetSizeX(uint64_t sp, uint64_t eid) {
  GET_BILLBOARD_OR_RETURN(sp, eid, 0.0f);
  return bb.size.x;
}
float Internals_BillboardRenderer_GetSizeY(uint64_t sp, uint64_t eid) {
  GET_BILLBOARD_OR_RETURN(sp, eid, 0.0f);
  return bb.size.y;
}
void Internals_BillboardRenderer_SetSizeX(uint64_t sp, uint64_t eid, float v) {
  GET_BILLBOARD_OR_RETURN(sp, eid, );
  bb.size.x = v;
}
void Internals_BillboardRenderer_SetSizeY(uint64_t sp, uint64_t eid, float v) {
  GET_BILLBOARD_OR_RETURN(sp, eid, );
  bb.size.y = v;
}
float Internals_BillboardRenderer_GetMinSize(uint64_t sp, uint64_t eid) {
  GET_BILLBOARD_OR_RETURN(sp, eid, 0.0f);
  return bb.min_size;
}
void Internals_BillboardRenderer_SetMinSize(uint64_t sp, uint64_t eid,
                                            float v) {
  GET_BILLBOARD_OR_RETURN(sp, eid, );
  bb.min_size = v;
}
float Internals_BillboardRenderer_GetMaxSize(uint64_t sp, uint64_t eid) {
  GET_BILLBOARD_OR_RETURN(sp, eid, 0.0f);
  return bb.max_size;
}
void Internals_BillboardRenderer_SetMaxSize(uint64_t sp, uint64_t eid,
                                            float v) {
  GET_BILLBOARD_OR_RETURN(sp, eid, );
  bb.max_size = v;
}
float Internals_BillboardRenderer_GetPivotX(uint64_t sp, uint64_t eid) {
  GET_BILLBOARD_OR_RETURN(sp, eid, 0.5f);
  return bb.pivot.x;
}
float Internals_BillboardRenderer_GetPivotY(uint64_t sp, uint64_t eid) {
  GET_BILLBOARD_OR_RETURN(sp, eid, 0.5f);
  return bb.pivot.y;
}
void Internals_BillboardRenderer_SetPivotX(uint64_t sp, uint64_t eid, float v) {
  GET_BILLBOARD_OR_RETURN(sp, eid, );
  bb.pivot.x = v;
}
void Internals_BillboardRenderer_SetPivotY(uint64_t sp, uint64_t eid, float v) {
  GET_BILLBOARD_OR_RETURN(sp, eid, );
  bb.pivot.y = v;
}
float Internals_BillboardRenderer_GetTintR(uint64_t sp, uint64_t eid) {
  GET_BILLBOARD_OR_RETURN(sp, eid, 1.0f);
  return bb.tint.r;
}
float Internals_BillboardRenderer_GetTintG(uint64_t sp, uint64_t eid) {
  GET_BILLBOARD_OR_RETURN(sp, eid, 1.0f);
  return bb.tint.g;
}
float Internals_BillboardRenderer_GetTintB(uint64_t sp, uint64_t eid) {
  GET_BILLBOARD_OR_RETURN(sp, eid, 1.0f);
  return bb.tint.b;
}
float Internals_BillboardRenderer_GetTintA(uint64_t sp, uint64_t eid) {
  GET_BILLBOARD_OR_RETURN(sp, eid, 1.0f);
  return bb.tint.a;
}
void Internals_BillboardRenderer_SetTintR(uint64_t sp, uint64_t eid, float v) {
  GET_BILLBOARD_OR_RETURN(sp, eid, );
  bb.tint.r = v;
}
void Internals_BillboardRenderer_SetTintG(uint64_t sp, uint64_t eid, float v) {
  GET_BILLBOARD_OR_RETURN(sp, eid, );
  bb.tint.g = v;
}
void Internals_BillboardRenderer_SetTintB(uint64_t sp, uint64_t eid, float v) {
  GET_BILLBOARD_OR_RETURN(sp, eid, );
  bb.tint.b = v;
}
void Internals_BillboardRenderer_SetTintA(uint64_t sp, uint64_t eid, float v) {
  GET_BILLBOARD_OR_RETURN(sp, eid, );
  bb.tint.a = v;
}
int Internals_BillboardRenderer_GetSortLayer(uint64_t sp, uint64_t eid) {
  GET_BILLBOARD_OR_RETURN(sp, eid, 0);
  return bb.sort_layer;
}
void Internals_BillboardRenderer_SetSortLayer(uint64_t sp, uint64_t eid,
                                              int v) {
  GET_BILLBOARD_OR_RETURN(sp, eid, );
  bb.sort_layer = v;
}
int Internals_BillboardRenderer_GetOcclusion(uint64_t sp, uint64_t eid) {
  GET_BILLBOARD_OR_RETURN(sp, eid, 0);
  return static_cast<int>(bb.occlusion);
}
void Internals_BillboardRenderer_SetOcclusion(uint64_t sp, uint64_t eid,
                                              int v) {
  GET_BILLBOARD_OR_RETURN(sp, eid, );
  bb.occlusion = static_cast<BillboardOcclusionMode>(v);
}
float Internals_BillboardRenderer_GetOccludedAlpha(uint64_t sp, uint64_t eid) {
  GET_BILLBOARD_OR_RETURN(sp, eid, 0.0f);
  return bb.occluded_alpha;
}
void Internals_BillboardRenderer_SetOccludedAlpha(uint64_t sp, uint64_t eid,
                                                  float v) {
  GET_BILLBOARD_OR_RETURN(sp, eid, );
  bb.occluded_alpha = v;
}

#undef GET_BILLBOARD_OR_RETURN

// --- BillboardTextComponent bindings ---

#define GET_BILLBOARD_TEXT_OR_RETURN(sp, eid, retval)       \
  VALIDATE_SCENE_OR_RETURN(sp, eid, retval);                \
  if (!scene->HasComponent<BillboardTextComponent>(handle)) \
    return retval;                                          \
  auto& bt = scene->GetComponent<BillboardTextComponent>(handle)

MonoString* Internals_BillboardText_GetText(uint64_t sp, uint64_t eid) {
  GET_BILLBOARD_TEXT_OR_RETURN(
      sp, eid, mono_string_new(Engine::script_manager().app_domain(), ""));
  return mono_string_new(Engine::script_manager().app_domain(),
                         bt.text.c_str());
}
void Internals_BillboardText_SetText(uint64_t sp, uint64_t eid,
                                     MonoString* v) {
  GET_BILLBOARD_TEXT_OR_RETURN(sp, eid, );
  char* cstr = mono_string_to_utf8(v);
  bt.text = cstr;
  mono_free(cstr);
}
MonoString* Internals_BillboardText_GetFontHandle(uint64_t sp, uint64_t eid) {
  GET_BILLBOARD_TEXT_OR_RETURN(
      sp, eid, mono_string_new(Engine::script_manager().app_domain(), ""));
  return mono_string_new(Engine::script_manager().app_domain(),
                         bt.font_handle.ToString().c_str());
}
void Internals_BillboardText_SetFontHandle(uint64_t sp, uint64_t eid,
                                           MonoString* v) {
  GET_BILLBOARD_TEXT_OR_RETURN(sp, eid, );
  char* cstr = mono_string_to_utf8(v);
  std::string handle_str(cstr);
  mono_free(cstr);
  if (handle_str.empty()) {
    bt.font_handle = AssetHandle{};
  } else {
    bt.font_handle = AssetHandle::FromString(handle_str);
    Engine::asset_manager().LoadSync(bt.font_handle);
  }
}
float Internals_BillboardText_GetFontSize(uint64_t sp, uint64_t eid) {
  GET_BILLBOARD_TEXT_OR_RETURN(sp, eid, 0.0f);
  return bt.font_size;
}
void Internals_BillboardText_SetFontSize(uint64_t sp, uint64_t eid, float v) {
  GET_BILLBOARD_TEXT_OR_RETURN(sp, eid, );
  bt.font_size = v;
}
float Internals_BillboardText_GetColorR(uint64_t sp, uint64_t eid) {
  GET_BILLBOARD_TEXT_OR_RETURN(sp, eid, 1.0f);
  return bt.color.r;
}
float Internals_BillboardText_GetColorG(uint64_t sp, uint64_t eid) {
  GET_BILLBOARD_TEXT_OR_RETURN(sp, eid, 1.0f);
  return bt.color.g;
}
float Internals_BillboardText_GetColorB(uint64_t sp, uint64_t eid) {
  GET_BILLBOARD_TEXT_OR_RETURN(sp, eid, 1.0f);
  return bt.color.b;
}
float Internals_BillboardText_GetColorA(uint64_t sp, uint64_t eid) {
  GET_BILLBOARD_TEXT_OR_RETURN(sp, eid, 1.0f);
  return bt.color.a;
}
void Internals_BillboardText_SetColorR(uint64_t sp, uint64_t eid, float v) {
  GET_BILLBOARD_TEXT_OR_RETURN(sp, eid, );
  bt.color.r = v;
}
void Internals_BillboardText_SetColorG(uint64_t sp, uint64_t eid, float v) {
  GET_BILLBOARD_TEXT_OR_RETURN(sp, eid, );
  bt.color.g = v;
}
void Internals_BillboardText_SetColorB(uint64_t sp, uint64_t eid, float v) {
  GET_BILLBOARD_TEXT_OR_RETURN(sp, eid, );
  bt.color.b = v;
}
void Internals_BillboardText_SetColorA(uint64_t sp, uint64_t eid, float v) {
  GET_BILLBOARD_TEXT_OR_RETURN(sp, eid, );
  bt.color.a = v;
}
int Internals_BillboardText_GetAlignment(uint64_t sp, uint64_t eid) {
  GET_BILLBOARD_TEXT_OR_RETURN(sp, eid, 0);
  return static_cast<int>(bt.alignment);
}
void Internals_BillboardText_SetAlignment(uint64_t sp, uint64_t eid, int v) {
  GET_BILLBOARD_TEXT_OR_RETURN(sp, eid, );
  bt.alignment = static_cast<TextAlignment>(v);
}
float Internals_BillboardText_GetMinSize(uint64_t sp, uint64_t eid) {
  GET_BILLBOARD_TEXT_OR_RETURN(sp, eid, 0.0f);
  return bt.min_size;
}
void Internals_BillboardText_SetMinSize(uint64_t sp, uint64_t eid, float v) {
  GET_BILLBOARD_TEXT_OR_RETURN(sp, eid, );
  bt.min_size = v;
}
float Internals_BillboardText_GetMaxSize(uint64_t sp, uint64_t eid) {
  GET_BILLBOARD_TEXT_OR_RETURN(sp, eid, 0.0f);
  return bt.max_size;
}
void Internals_BillboardText_SetMaxSize(uint64_t sp, uint64_t eid, float v) {
  GET_BILLBOARD_TEXT_OR_RETURN(sp, eid, );
  bt.max_size = v;
}
int Internals_BillboardText_GetSortLayer(uint64_t sp, uint64_t eid) {
  GET_BILLBOARD_TEXT_OR_RETURN(sp, eid, 0);
  return bt.sort_layer;
}
void Internals_BillboardText_SetSortLayer(uint64_t sp, uint64_t eid, int v) {
  GET_BILLBOARD_TEXT_OR_RETURN(sp, eid, );
  bt.sort_layer = v;
}
int Internals_BillboardText_GetOcclusion(uint64_t sp, uint64_t eid) {
  GET_BILLBOARD_TEXT_OR_RETURN(sp, eid, 0);
  return static_cast<int>(bt.occlusion);
}
void Internals_BillboardText_SetOcclusion(uint64_t sp, uint64_t eid, int v) {
  GET_BILLBOARD_TEXT_OR_RETURN(sp, eid, );
  bt.occlusion = static_cast<BillboardOcclusionMode>(v);
}
float Internals_BillboardText_GetOccludedAlpha(uint64_t sp, uint64_t eid) {
  GET_BILLBOARD_TEXT_OR_RETURN(sp, eid, 0.0f);
  return bt.occluded_alpha;
}
void Internals_BillboardText_SetOccludedAlpha(uint64_t sp, uint64_t eid,
                                              float v) {
  GET_BILLBOARD_TEXT_OR_RETURN(sp, eid, );
  bt.occluded_alpha = v;
}

#undef GET_BILLBOARD_TEXT_OR_RETURN

// --- Audio bindings ---

uint64_t Internals_Audio_StartClip(MonoString* clip, int bus, float volume,
                                   float pitch, float pan, bool loop,
                                   float fade_in) {
  SoundParams params;
  params.bus = static_cast<AudioBus>(bus);
  params.volume = volume;
  params.pitch = pitch;
  params.pan = pan;
  params.loop = loop;
  params.fade_in = fade_in;
  return Engine::audio().Play(ReadAssetHandle(clip), params).Id();
}

void Internals_Audio_PlayAtClip(MonoString* clip, float x, float y, float z,
                                int bus, float volume, float minDist,
                                float maxDist, float pitch) {
  Engine::audio().PlaySoundAt(ReadAssetHandle(clip), {x, y, z},
                              static_cast<AudioBus>(bus), volume, minDist,
                              maxDist, pitch);
}

void Internals_Audio_PreloadClip(MonoString* clip) {
  Engine::audio().Preload(ReadAssetHandle(clip));
}

void Internals_Audio_StopVoice(uint64_t voice, float fade) {
  Engine::audio().Stop(SoundHandle(voice), fade);
}

bool Internals_Audio_IsVoicePlaying(uint64_t voice) {
  return Engine::audio().IsPlaying(SoundHandle(voice));
}

float Internals_Audio_GetVoiceVolume(uint64_t voice) {
  return Engine::audio().GetSoundVolume(SoundHandle(voice));
}

void Internals_Audio_SetVoiceVolume(uint64_t voice, float volume) {
  Engine::audio().SetSoundVolume(SoundHandle(voice), volume);
}

float Internals_Audio_GetVoicePitch(uint64_t voice) {
  return Engine::audio().GetSoundPitch(SoundHandle(voice));
}

void Internals_Audio_SetVoicePitch(uint64_t voice, float pitch) {
  Engine::audio().SetSoundPitch(SoundHandle(voice), pitch);
}

float Internals_Audio_GetVoicePan(uint64_t voice) {
  return Engine::audio().GetSoundPan(SoundHandle(voice));
}

void Internals_Audio_SetVoicePan(uint64_t voice, float pan) {
  Engine::audio().SetSoundPan(SoundHandle(voice), pan);
}

void Internals_Audio_PlayMusicClip(MonoString* clip, float volume,
                                   float fade) {
  Engine::audio().PlayMusic(ReadAssetHandle(clip), volume, fade);
}

void Internals_Audio_StopMusic(float fade) {
  Engine::audio().StopMusic(fade);
}

void Internals_Audio_SetMusicLevel(float level) {
  Engine::audio().SetMusicLevel(level);
}

float Internals_Audio_GetMusicLevel() {
  return Engine::audio().GetMusicLevel();
}

void Internals_Audio_SetMusicCutoff(float hz) {
  Engine::audio().SetMusicCutoff(hz);
}

float Internals_Audio_GetMusicCutoff() {
  return Engine::audio().GetMusicCutoff();
}

void Internals_Audio_SetMasterVolume(float volume) {
  Engine::audio().SetMasterVolume(volume);
}

float Internals_Audio_GetMasterVolume() {
  return Engine::audio().GetMasterVolume();
}

void Internals_Audio_SetSFXVolume(float volume) {
  Engine::audio().SetSFXVolume(volume);
}

float Internals_Audio_GetSFXVolume() {
  return Engine::audio().GetSFXVolume();
}

void Internals_Audio_SetMusicVolume(float volume) {
  Engine::audio().SetMusicVolume(volume);
}

float Internals_Audio_GetMusicVolume() {
  return Engine::audio().GetMusicVolume();
}

// --- Time ---

float Internals_Time_GetDeltaTime() {
  return Engine::app().GetDeltaTime();
}

float Internals_Time_GetTimeScale() {
  return Engine::app().GetTimeScale();
}

void Internals_Time_SetTimeScale(float value) {
  Engine::app().SetTimeScale(value);
}

float Internals_Time_GetElapsedTime() {
  return Time::GetTime();
}

// --- Scene ---

MonoObject* Internals_Scene_FindEntity(uint64_t scene_ptr, MonoString* name) {
  if (scene_ptr == 0) {
    return nullptr;
  }
  Scene* scene = reinterpret_cast<Scene*>(scene_ptr);
  char* cstr = mono_string_to_utf8(name);
  entt::entity entity = scene->FindEntityByName(cstr);
  mono_free(cstr);
  if (entity == entt::null) {
    return nullptr;
  }
  return Engine::script_manager().CreateCSharpEntity(scene, entity);
}

MonoObject* Internals_Scene_CreateEntity(uint64_t scene_ptr, MonoString* name) {
  if (scene_ptr == 0) {
    return nullptr;
  }
  Scene* scene = reinterpret_cast<Scene*>(scene_ptr);
  if (!scene) {
    LOG_ERROR("Scene_CreateEntity: no active scene");
    return nullptr;
  }
  char* cstr = mono_string_to_utf8(name);
  Entity entity = scene->CreateEntity(cstr);
  mono_free(cstr);
  return Engine::script_manager().CreateCSharpEntity(scene, entity.handle());
}

void Internals_Scene_DestroyEntity(uint64_t scene_ptr, uint64_t entity_id) {
  if (scene_ptr == 0) {
    return;
  }
  Scene* scene = reinterpret_cast<Scene*>(scene_ptr);
  entt::entity handle = static_cast<entt::entity>(entity_id);
  if (!scene->HasEntity(handle)) {
    return;
  }
  Entity entity{handle, scene};
  scene->RemoveEntity(entity);
}

MonoObject* Internals_Behavior_GetComponent(Scene* scene, entt::entity entity,
                                            MonoString* str) {
  char* cstr = mono_string_to_utf8(str);
  MonoObject* component =
      Engine::script_manager().GetComponentByName(scene, entity, cstr);
  mono_free(cstr);
  return component;
}

bool Internals_Behavior_HasComponent(Scene* scene, entt::entity entity,
                                     MonoString* str) {
  char* cstr = mono_string_to_utf8(str);
  bool hasComponent =
      Engine::script_manager().HasComponentByName(scene, entity, cstr);
  mono_free(cstr);
  return hasComponent;
}

float Internals_TransformComponent_GetPositionX(Scene* scene,
                                                entt::entity entity) {
  return scene->GetComponent<TransformComponent>(entity).GetPosition().x;
}

void Internals_TransformComponent_SetPositionX(Scene* scene,
                                               entt::entity entity,
                                               float value) {
  auto& c = scene->GetComponent<TransformComponent>(entity);
  if (c.GetPosition().x == value) {
    return;
  }
  c.PositionMut().x = value;
  c.MarkChanged();
}

float Internals_TransformComponent_GetPositionY(Scene* scene,
                                                entt::entity entity) {
  return scene->GetComponent<TransformComponent>(entity).GetPosition().y;
}

void Internals_TransformComponent_SetPositionY(Scene* scene,
                                               entt::entity entity,
                                               float value) {
  auto& c = scene->GetComponent<TransformComponent>(entity);
  if (c.GetPosition().y == value) {
    return;
  }
  c.PositionMut().y = value;
  c.MarkChanged();
}

float Internals_TransformComponent_GetPositionZ(Scene* scene,
                                                entt::entity entity) {
  return scene->GetComponent<TransformComponent>(entity).GetPosition().z;
}

void Internals_TransformComponent_SetPositionZ(Scene* scene,
                                               entt::entity entity,
                                               float value) {
  auto& c = scene->GetComponent<TransformComponent>(entity);
  if (c.GetPosition().z == value) {
    return;
  }
  c.PositionMut().z = value;
  c.MarkChanged();
}

float Internals_TransformComponent_GetRotationX(Scene* scene,
                                                entt::entity entity) {
  return scene->GetComponent<TransformComponent>(entity).GetRotation().x;
}

void Internals_TransformComponent_SetRotationX(Scene* scene,
                                               entt::entity entity,
                                               float value) {
  auto& c = scene->GetComponent<TransformComponent>(entity);
  if (c.GetRotation().x == value) {
    return;
  }
  c.RotationMut().x = value;
  c.MarkChanged();
}

float Internals_TransformComponent_GetRotationY(Scene* scene,
                                                entt::entity entity) {
  return scene->GetComponent<TransformComponent>(entity).GetRotation().y;
}

void Internals_TransformComponent_SetRotationY(Scene* scene,
                                               entt::entity entity,
                                               float value) {
  auto& c = scene->GetComponent<TransformComponent>(entity);
  if (c.GetRotation().y == value) {
    return;
  }
  c.RotationMut().y = value;
  c.MarkChanged();
}

float Internals_TransformComponent_GetRotationZ(Scene* scene,
                                                entt::entity entity) {
  return scene->GetComponent<TransformComponent>(entity).GetRotation().z;
}

void Internals_TransformComponent_SetRotationZ(Scene* scene,
                                               entt::entity entity,
                                               float value) {
  auto& c = scene->GetComponent<TransformComponent>(entity);
  if (c.GetRotation().z == value) {
    return;
  }
  c.RotationMut().z = value;
  c.MarkChanged();
}

float Internals_TransformComponent_GetScaleX(Scene* scene,
                                             entt::entity entity) {
  return scene->GetComponent<TransformComponent>(entity).GetScale().x;
}

void Internals_TransformComponent_SetScaleX(Scene* scene, entt::entity entity,
                                            float value) {
  auto& c = scene->GetComponent<TransformComponent>(entity);
  if (c.GetScale().x == value) {
    return;
  }
  c.ScaleMut().x = value;
  c.MarkChanged();
}

float Internals_TransformComponent_GetScaleY(Scene* scene,
                                             entt::entity entity) {
  return scene->GetComponent<TransformComponent>(entity).GetScale().y;
}

void Internals_TransformComponent_SetScaleY(Scene* scene, entt::entity entity,
                                            float value) {
  auto& c = scene->GetComponent<TransformComponent>(entity);
  if (c.GetScale().y == value) {
    return;
  }
  c.ScaleMut().y = value;
  c.MarkChanged();
}

float Internals_TransformComponent_GetScaleZ(Scene* scene,
                                             entt::entity entity) {
  return scene->GetComponent<TransformComponent>(entity).GetScale().z;
}

void Internals_TransformComponent_SetScaleZ(Scene* scene, entt::entity entity,
                                            float value) {
  auto& c = scene->GetComponent<TransformComponent>(entity);
  if (c.GetScale().z == value) {
    return;
  }
  c.ScaleMut().z = value;
  c.MarkChanged();
}

// Whole-vector setters: one managed to native call instead of three.
void Internals_TransformComponent_SetPosition(Scene* scene, entt::entity entity,
                                              float x, float y, float z) {
  auto& c = scene->GetComponent<TransformComponent>(entity);
  glm::vec3 value(x, y, z);
  if (c.GetPosition() != value) {
    c.SetPosition(value);
  }
}

void Internals_TransformComponent_SetRotation(Scene* scene, entt::entity entity,
                                              float x, float y, float z) {
  auto& c = scene->GetComponent<TransformComponent>(entity);
  glm::vec3 value(x, y, z);
  if (c.GetRotation() != value) {
    c.SetRotation(value);
  }
}

void Internals_TransformComponent_SetScale(Scene* scene, entt::entity entity,
                                           float x, float y, float z) {
  auto& c = scene->GetComponent<TransformComponent>(entity);
  glm::vec3 value(x, y, z);
  if (c.GetScale() != value) {
    c.SetScale(value);
  }
}

// --- BoxColliderComponent ---
float Internals_BoxCollider_GetOffsetX(Scene* scene, entt::entity entity) {
  return scene->GetComponent<BoxColliderComponent>(entity).offset.x;
}

float Internals_BoxCollider_GetOffsetY(Scene* scene, entt::entity entity) {
  return scene->GetComponent<BoxColliderComponent>(entity).offset.y;
}

float Internals_BoxCollider_GetOffsetZ(Scene* scene, entt::entity entity) {
  return scene->GetComponent<BoxColliderComponent>(entity).offset.z;
}

void Internals_BoxCollider_SetOffsetX(Scene* scene, entt::entity entity,
                                      float v) {
  scene->GetComponent<BoxColliderComponent>(entity).offset.x = v;
}

void Internals_BoxCollider_SetOffsetY(Scene* scene, entt::entity entity,
                                      float v) {
  scene->GetComponent<BoxColliderComponent>(entity).offset.y = v;
}

void Internals_BoxCollider_SetOffsetZ(Scene* scene, entt::entity entity,
                                      float v) {
  scene->GetComponent<BoxColliderComponent>(entity).offset.z = v;
}

float Internals_BoxCollider_GetHalfExtentsX(Scene* scene, entt::entity entity) {
  return scene->GetComponent<BoxColliderComponent>(entity).half_extents.x;
}

float Internals_BoxCollider_GetHalfExtentsY(Scene* scene, entt::entity entity) {
  return scene->GetComponent<BoxColliderComponent>(entity).half_extents.y;
}

float Internals_BoxCollider_GetHalfExtentsZ(Scene* scene, entt::entity entity) {
  return scene->GetComponent<BoxColliderComponent>(entity).half_extents.z;
}

void Internals_BoxCollider_SetHalfExtentsX(Scene* scene, entt::entity entity,
                                           float v) {
  scene->GetComponent<BoxColliderComponent>(entity).half_extents.x = v;
}

void Internals_BoxCollider_SetHalfExtentsY(Scene* scene, entt::entity entity,
                                           float v) {
  scene->GetComponent<BoxColliderComponent>(entity).half_extents.y = v;
}

void Internals_BoxCollider_SetHalfExtentsZ(Scene* scene, entt::entity entity,
                                           float v) {
  scene->GetComponent<BoxColliderComponent>(entity).half_extents.z = v;
}

bool Internals_BoxCollider_GetIsTrigger(Scene* scene, entt::entity entity) {
  return scene->GetComponent<BoxColliderComponent>(entity).is_trigger;
}

void Internals_BoxCollider_SetIsTrigger(Scene* scene, entt::entity entity,
                                        bool v) {
  scene->GetComponent<BoxColliderComponent>(entity).is_trigger = v;
}

// --- SphereColliderComponent ---
float Internals_SphereCollider_GetOffsetX(Scene* scene, entt::entity entity) {
  return scene->GetComponent<SphereColliderComponent>(entity).offset.x;
}

float Internals_SphereCollider_GetOffsetY(Scene* scene, entt::entity entity) {
  return scene->GetComponent<SphereColliderComponent>(entity).offset.y;
}

float Internals_SphereCollider_GetOffsetZ(Scene* scene, entt::entity entity) {
  return scene->GetComponent<SphereColliderComponent>(entity).offset.z;
}

void Internals_SphereCollider_SetOffsetX(Scene* scene, entt::entity entity,
                                         float v) {
  scene->GetComponent<SphereColliderComponent>(entity).offset.x = v;
}

void Internals_SphereCollider_SetOffsetY(Scene* scene, entt::entity entity,
                                         float v) {
  scene->GetComponent<SphereColliderComponent>(entity).offset.y = v;
}

void Internals_SphereCollider_SetOffsetZ(Scene* scene, entt::entity entity,
                                         float v) {
  scene->GetComponent<SphereColliderComponent>(entity).offset.z = v;
}

float Internals_SphereCollider_GetRadius(Scene* scene, entt::entity entity) {
  return scene->GetComponent<SphereColliderComponent>(entity).radius;
}

void Internals_SphereCollider_SetRadius(Scene* scene, entt::entity entity,
                                        float v) {
  scene->GetComponent<SphereColliderComponent>(entity).radius = v;
}

bool Internals_SphereCollider_GetIsTrigger(Scene* scene, entt::entity entity) {
  return scene->GetComponent<SphereColliderComponent>(entity).is_trigger;
}

void Internals_SphereCollider_SetIsTrigger(Scene* scene, entt::entity entity,
                                           bool v) {
  scene->GetComponent<SphereColliderComponent>(entity).is_trigger = v;
}

// --- CapsuleColliderComponent ---
float Internals_CapsuleCollider_GetOffsetX(Scene* scene, entt::entity entity) {
  return scene->GetComponent<CapsuleColliderComponent>(entity).offset.x;
}

float Internals_CapsuleCollider_GetOffsetY(Scene* scene, entt::entity entity) {
  return scene->GetComponent<CapsuleColliderComponent>(entity).offset.y;
}

float Internals_CapsuleCollider_GetOffsetZ(Scene* scene, entt::entity entity) {
  return scene->GetComponent<CapsuleColliderComponent>(entity).offset.z;
}

void Internals_CapsuleCollider_SetOffsetX(Scene* scene, entt::entity entity,
                                          float v) {
  scene->GetComponent<CapsuleColliderComponent>(entity).offset.x = v;
}

void Internals_CapsuleCollider_SetOffsetY(Scene* scene, entt::entity entity,
                                          float v) {
  scene->GetComponent<CapsuleColliderComponent>(entity).offset.y = v;
}

void Internals_CapsuleCollider_SetOffsetZ(Scene* scene, entt::entity entity,
                                          float v) {
  scene->GetComponent<CapsuleColliderComponent>(entity).offset.z = v;
}

float Internals_CapsuleCollider_GetRadius(Scene* scene, entt::entity entity) {
  return scene->GetComponent<CapsuleColliderComponent>(entity).radius;
}

void Internals_CapsuleCollider_SetRadius(Scene* scene, entt::entity entity,
                                         float v) {
  scene->GetComponent<CapsuleColliderComponent>(entity).radius = v;
}

float Internals_CapsuleCollider_GetHeight(Scene* scene, entt::entity entity) {
  return scene->GetComponent<CapsuleColliderComponent>(entity).height;
}

void Internals_CapsuleCollider_SetHeight(Scene* scene, entt::entity entity,
                                         float v) {
  scene->GetComponent<CapsuleColliderComponent>(entity).height = v;
}

int32_t Internals_CapsuleCollider_GetAxis(Scene* scene, entt::entity entity) {
  return (int32_t)scene->GetComponent<CapsuleColliderComponent>(entity).axis;
}

void Internals_CapsuleCollider_SetAxis(Scene* scene, entt::entity entity,
                                       int32_t v) {
  scene->GetComponent<CapsuleColliderComponent>(entity).axis = (CapsuleAxis)v;
}

bool Internals_CapsuleCollider_GetIsTrigger(Scene* scene, entt::entity entity) {
  return scene->GetComponent<CapsuleColliderComponent>(entity).is_trigger;
}

void Internals_CapsuleCollider_SetIsTrigger(Scene* scene, entt::entity entity,
                                            bool v) {
  scene->GetComponent<CapsuleColliderComponent>(entity).is_trigger = v;
}

// --- CharacterControllerComponent ---
// Input is set per frame and consumed by the system before the physics step.
void Internals_CharacterController_Move(Scene* scene, entt::entity entity,
                                        float x, float y, float z) {
  scene->GetComponent<CharacterControllerComponent>(entity).move_input =
      {x, y, z};
}

void Internals_CharacterController_Jump(Scene* scene, entt::entity entity) {
  scene->GetComponent<CharacterControllerComponent>(entity).jump_requested =
      true;
}

bool Internals_CharacterController_GetIsGrounded(Scene* scene,
                                                 entt::entity entity) {
  return scene->GetComponent<CharacterControllerComponent>(entity).grounded;
}

uint64_t Internals_CharacterController_GetGroundEntity(Scene* scene,
                                                       entt::entity entity) {
  auto& c = scene->GetComponent<CharacterControllerComponent>(entity);
  return static_cast<uint64_t>(c.ground_entity);
}

float Internals_CharacterController_GetGroundNormalX(Scene* scene,
                                                     entt::entity entity) {
  return scene->GetComponent<CharacterControllerComponent>(entity)
      .ground_normal.x;
}

float Internals_CharacterController_GetGroundNormalY(Scene* scene,
                                                     entt::entity entity) {
  return scene->GetComponent<CharacterControllerComponent>(entity)
      .ground_normal.y;
}

float Internals_CharacterController_GetGroundNormalZ(Scene* scene,
                                                     entt::entity entity) {
  return scene->GetComponent<CharacterControllerComponent>(entity)
      .ground_normal.z;
}

float Internals_CharacterController_GetMaxSpeed(Scene* scene,
                                                entt::entity entity) {
  return scene->GetComponent<CharacterControllerComponent>(entity).max_speed;
}

void Internals_CharacterController_SetMaxSpeed(Scene* scene,
                                               entt::entity entity, float v) {
  scene->GetComponent<CharacterControllerComponent>(entity).max_speed = v;
}

float Internals_CharacterController_GetAcceleration(Scene* scene,
                                                    entt::entity entity) {
  return scene->GetComponent<CharacterControllerComponent>(entity)
      .acceleration;
}

void Internals_CharacterController_SetAcceleration(Scene* scene,
                                                   entt::entity entity,
                                                   float v) {
  scene->GetComponent<CharacterControllerComponent>(entity).acceleration = v;
}

float Internals_CharacterController_GetAirAcceleration(Scene* scene,
                                                       entt::entity entity) {
  return scene->GetComponent<CharacterControllerComponent>(entity)
      .air_acceleration;
}

void Internals_CharacterController_SetAirAcceleration(Scene* scene,
                                                      entt::entity entity,
                                                      float v) {
  scene->GetComponent<CharacterControllerComponent>(entity).air_acceleration =
      v;
}

float Internals_CharacterController_GetJumpSpeed(Scene* scene,
                                                 entt::entity entity) {
  return scene->GetComponent<CharacterControllerComponent>(entity).jump_speed;
}

void Internals_CharacterController_SetJumpSpeed(Scene* scene,
                                                entt::entity entity, float v) {
  scene->GetComponent<CharacterControllerComponent>(entity).jump_speed = v;
}

float Internals_CharacterController_GetUprightStiffness(Scene* scene,
                                                        entt::entity entity) {
  return scene->GetComponent<CharacterControllerComponent>(entity)
      .upright_stiffness;
}

void Internals_CharacterController_SetUprightStiffness(Scene* scene,
                                                       entt::entity entity,
                                                       float v) {
  scene->GetComponent<CharacterControllerComponent>(entity)
      .upright_stiffness = v;
}

float Internals_CharacterController_GetUprightDamping(Scene* scene,
                                                      entt::entity entity) {
  return scene->GetComponent<CharacterControllerComponent>(entity)
      .upright_damping;
}

void Internals_CharacterController_SetUprightDamping(Scene* scene,
                                                     entt::entity entity,
                                                     float v) {
  scene->GetComponent<CharacterControllerComponent>(entity).upright_damping =
      v;
}

float Internals_CharacterController_GetGroundCheckDistance(
    Scene* scene, entt::entity entity) {
  return scene->GetComponent<CharacterControllerComponent>(entity)
      .ground_check_distance;
}

void Internals_CharacterController_SetGroundCheckDistance(Scene* scene,
                                                          entt::entity entity,
                                                          float v) {
  scene->GetComponent<CharacterControllerComponent>(entity)
      .ground_check_distance = v;
}

float Internals_CharacterController_GetMaxSlopeDegrees(Scene* scene,
                                                       entt::entity entity) {
  return scene->GetComponent<CharacterControllerComponent>(entity)
      .max_slope_degrees;
}

void Internals_CharacterController_SetMaxSlopeDegrees(Scene* scene,
                                                      entt::entity entity,
                                                      float v) {
  scene->GetComponent<CharacterControllerComponent>(entity)
      .max_slope_degrees = v;
}

bool Internals_CharacterController_GetInheritPlatformVelocity(
    Scene* scene, entt::entity entity) {
  return scene->GetComponent<CharacterControllerComponent>(entity)
      .inherit_platform_velocity;
}

void Internals_CharacterController_SetInheritPlatformVelocity(
    Scene* scene, entt::entity entity, bool v) {
  scene->GetComponent<CharacterControllerComponent>(entity)
      .inherit_platform_velocity = v;
}

// --- ConstraintComponent ---
// Most setters flag a rebuild: a Jolt constraint bakes its settings at
// construction, so changing one means building a new constraint.
int32_t Internals_Constraint_GetType(Scene* scene, entt::entity entity) {
  return (int32_t)scene->GetComponent<ConstraintComponent>(entity).type;
}

void Internals_Constraint_SetType(Scene* scene, entt::entity entity,
                                  int32_t v) {
  auto& c = scene->GetComponent<ConstraintComponent>(entity);
  c.type = (ConstraintType)v;
  c.needs_rebuild = true;
}

// Target is addressed by UUID so it survives serialization; from C# it is
// more natural to hand over the entity itself.
void Internals_Constraint_SetTarget(Scene* scene, entt::entity entity,
                                    uint64_t target_id) {
  auto& c = scene->GetComponent<ConstraintComponent>(entity);
  entt::entity target = static_cast<entt::entity>(target_id);
  if (target == entt::null || !scene->HasEntity(target)) {
    c.target = urkern::UUID();
  } else {
    c.target = scene->GetComponent<IdComponent>(target).Id;
  }
  c.needs_rebuild = true;
}

uint64_t Internals_Constraint_GetTarget(Scene* scene, entt::entity entity) {
  auto& c = scene->GetComponent<ConstraintComponent>(entity);
  entt::entity target = scene->FindEntityByUUID(c.target);
  return static_cast<uint64_t>(target);
}

void Internals_Constraint_SetAnchorA(Scene* scene, entt::entity entity,
                                     float x, float y, float z) {
  auto& c = scene->GetComponent<ConstraintComponent>(entity);
  c.anchor_a = {x, y, z};
  c.needs_rebuild = true;
}

float Internals_Constraint_GetAnchorAX(Scene* scene, entt::entity entity) {
  return scene->GetComponent<ConstraintComponent>(entity).anchor_a.x;
}

float Internals_Constraint_GetAnchorAY(Scene* scene, entt::entity entity) {
  return scene->GetComponent<ConstraintComponent>(entity).anchor_a.y;
}

float Internals_Constraint_GetAnchorAZ(Scene* scene, entt::entity entity) {
  return scene->GetComponent<ConstraintComponent>(entity).anchor_a.z;
}

void Internals_Constraint_SetAnchorB(Scene* scene, entt::entity entity,
                                     float x, float y, float z) {
  auto& c = scene->GetComponent<ConstraintComponent>(entity);
  c.anchor_b = {x, y, z};
  c.needs_rebuild = true;
}

float Internals_Constraint_GetAnchorBX(Scene* scene, entt::entity entity) {
  return scene->GetComponent<ConstraintComponent>(entity).anchor_b.x;
}

float Internals_Constraint_GetAnchorBY(Scene* scene, entt::entity entity) {
  return scene->GetComponent<ConstraintComponent>(entity).anchor_b.y;
}

float Internals_Constraint_GetAnchorBZ(Scene* scene, entt::entity entity) {
  return scene->GetComponent<ConstraintComponent>(entity).anchor_b.z;
}

void Internals_Constraint_SetAxis(Scene* scene, entt::entity entity, float x,
                                  float y, float z) {
  auto& c = scene->GetComponent<ConstraintComponent>(entity);
  c.axis = {x, y, z};
  c.needs_rebuild = true;
}

float Internals_Constraint_GetAxisX(Scene* scene, entt::entity entity) {
  return scene->GetComponent<ConstraintComponent>(entity).axis.x;
}

float Internals_Constraint_GetAxisY(Scene* scene, entt::entity entity) {
  return scene->GetComponent<ConstraintComponent>(entity).axis.y;
}

float Internals_Constraint_GetAxisZ(Scene* scene, entt::entity entity) {
  return scene->GetComponent<ConstraintComponent>(entity).axis.z;
}

float Internals_Constraint_GetMinDistance(Scene* scene, entt::entity entity) {
  return scene->GetComponent<ConstraintComponent>(entity).min_distance;
}

void Internals_Constraint_SetMinDistance(Scene* scene, entt::entity entity,
                                         float v) {
  auto& c = scene->GetComponent<ConstraintComponent>(entity);
  c.SetDistanceRuntime(v, c.max_distance);
}

float Internals_Constraint_GetMaxDistance(Scene* scene, entt::entity entity) {
  return scene->GetComponent<ConstraintComponent>(entity).max_distance;
}

void Internals_Constraint_SetMaxDistance(Scene* scene, entt::entity entity,
                                         float v) {
  auto& c = scene->GetComponent<ConstraintComponent>(entity);
  c.SetDistanceRuntime(c.min_distance, v);
}

float Internals_Constraint_GetLimitMin(Scene* scene, entt::entity entity) {
  return scene->GetComponent<ConstraintComponent>(entity).limit_min;
}

void Internals_Constraint_SetLimitMin(Scene* scene, entt::entity entity,
                                      float v) {
  auto& c = scene->GetComponent<ConstraintComponent>(entity);
  c.limit_min = v;
  c.needs_rebuild = true;
}

float Internals_Constraint_GetLimitMax(Scene* scene, entt::entity entity) {
  return scene->GetComponent<ConstraintComponent>(entity).limit_max;
}

void Internals_Constraint_SetLimitMax(Scene* scene, entt::entity entity,
                                      float v) {
  auto& c = scene->GetComponent<ConstraintComponent>(entity);
  c.limit_max = v;
  c.needs_rebuild = true;
}

float Internals_Constraint_GetSpringFrequency(Scene* scene,
                                              entt::entity entity) {
  return scene->GetComponent<ConstraintComponent>(entity).spring_frequency;
}

void Internals_Constraint_SetSpringFrequency(Scene* scene, entt::entity entity,
                                             float v) {
  auto& c = scene->GetComponent<ConstraintComponent>(entity);
  c.spring_frequency = v;
  c.needs_rebuild = true;
}

float Internals_Constraint_GetSpringDamping(Scene* scene,
                                            entt::entity entity) {
  return scene->GetComponent<ConstraintComponent>(entity).spring_damping;
}

void Internals_Constraint_SetSpringDamping(Scene* scene, entt::entity entity,
                                           float v) {
  auto& c = scene->GetComponent<ConstraintComponent>(entity);
  c.spring_damping = v;
  c.needs_rebuild = true;
}

float Internals_Constraint_GetBreakForce(Scene* scene, entt::entity entity) {
  return scene->GetComponent<ConstraintComponent>(entity).break_force;
}

// Polled against, not baked in, so this one needs no rebuild.
void Internals_Constraint_SetBreakForce(Scene* scene, entt::entity entity,
                                        float v) {
  scene->GetComponent<ConstraintComponent>(entity).break_force = v;
}

bool Internals_Constraint_GetEnabled(Scene* scene, entt::entity entity) {
  return scene->GetComponent<ConstraintComponent>(entity).enabled;
}

// Applied to the live constraint without a rebuild.
void Internals_Constraint_SetEnabled(Scene* scene, entt::entity entity,
                                     bool v) {
  scene->GetComponent<ConstraintComponent>(entity).enabled = v;
}

bool Internals_Constraint_GetIsBroken(Scene* scene, entt::entity entity) {
  return scene->GetComponent<ConstraintComponent>(entity).broken;
}

// Clearing the broken latch lets the constraint be rebuilt next frame.
void Internals_Constraint_Reset(Scene* scene, entt::entity entity) {
  auto& c = scene->GetComponent<ConstraintComponent>(entity);
  c.broken = false;
  c.needs_rebuild = true;
}

// --- RigidBodyComponent ---
// All runtime physics access goes through RigidBodyComponent C++ API,
// which is the single source of truth for both C++ and C# callers.
int32_t Internals_RigidBody_GetType(Scene* scene, entt::entity entity) {
  return (int32_t)scene->GetComponent<RigidBodyComponent>(entity).type;
}

void Internals_RigidBody_SetType(Scene* scene, entt::entity entity, int32_t v) {
  auto& rb = scene->GetComponent<RigidBodyComponent>(entity);
  rb.type = (RigidBodyType)v;
  rb.needs_recreate = true;
}

float Internals_RigidBody_GetMass(Scene* scene, entt::entity entity) {
  return scene->GetComponent<RigidBodyComponent>(entity).mass;
}

void Internals_RigidBody_SetMass(Scene* scene, entt::entity entity, float v) {
  scene->GetComponent<RigidBodyComponent>(entity).SetMassRuntime(v);
}

float Internals_RigidBody_GetLinearVelocityX(Scene* scene,
                                             entt::entity entity) {
  return scene->GetComponent<RigidBodyComponent>(entity).GetLinearVelocity().x;
}

float Internals_RigidBody_GetLinearVelocityY(Scene* scene,
                                             entt::entity entity) {
  return scene->GetComponent<RigidBodyComponent>(entity).GetLinearVelocity().y;
}

float Internals_RigidBody_GetLinearVelocityZ(Scene* scene,
                                             entt::entity entity) {
  return scene->GetComponent<RigidBodyComponent>(entity).GetLinearVelocity().z;
}

void Internals_RigidBody_SetLinearVelocity(Scene* scene, entt::entity entity,
                                           float x, float y, float z) {
  scene->GetComponent<RigidBodyComponent>(entity).SetLinearVelocity({x, y, z});
}

float Internals_RigidBody_GetAngularVelocityX(Scene* scene,
                                              entt::entity entity) {
  return scene->GetComponent<RigidBodyComponent>(entity).GetAngularVelocity().x;
}

float Internals_RigidBody_GetAngularVelocityY(Scene* scene,
                                              entt::entity entity) {
  return scene->GetComponent<RigidBodyComponent>(entity).GetAngularVelocity().y;
}

float Internals_RigidBody_GetAngularVelocityZ(Scene* scene,
                                              entt::entity entity) {
  return scene->GetComponent<RigidBodyComponent>(entity).GetAngularVelocity().z;
}

void Internals_RigidBody_SetAngularVelocity(Scene* scene, entt::entity entity,
                                            float x, float y, float z) {
  scene->GetComponent<RigidBodyComponent>(entity).SetAngularVelocity({x, y, z});
}

float Internals_RigidBody_GetFriction(Scene* scene, entt::entity entity) {
  return scene->GetComponent<RigidBodyComponent>(entity).friction;
}

void Internals_RigidBody_SetFriction(Scene* scene, entt::entity entity,
                                     float v) {
  scene->GetComponent<RigidBodyComponent>(entity).SetFrictionRuntime(v);
}

float Internals_RigidBody_GetRestitution(Scene* scene, entt::entity entity) {
  return scene->GetComponent<RigidBodyComponent>(entity).restitution;
}

void Internals_RigidBody_SetRestitution(Scene* scene, entt::entity entity,
                                        float v) {
  scene->GetComponent<RigidBodyComponent>(entity).SetRestitutionRuntime(v);
}

float Internals_RigidBody_GetLinearDamping(Scene* scene, entt::entity entity) {
  return scene->GetComponent<RigidBodyComponent>(entity).linear_damping;
}

void Internals_RigidBody_SetLinearDamping(Scene* scene, entt::entity entity,
                                          float v) {
  scene->GetComponent<RigidBodyComponent>(entity).SetLinearDampingRuntime(v);
}

float Internals_RigidBody_GetAngularDamping(Scene* scene, entt::entity entity) {
  return scene->GetComponent<RigidBodyComponent>(entity).angular_damping;
}

void Internals_RigidBody_SetAngularDamping(Scene* scene, entt::entity entity,
                                           float v) {
  scene->GetComponent<RigidBodyComponent>(entity).SetAngularDampingRuntime(v);
}

void Internals_RigidBody_AddForce(Scene* scene, entt::entity entity, float x,
                                  float y, float z) {
  scene->GetComponent<RigidBodyComponent>(entity).AddForce({x, y, z});
}

void Internals_RigidBody_AddImpulse(Scene* scene, entt::entity entity, float x,
                                    float y, float z) {
  scene->GetComponent<RigidBodyComponent>(entity).AddImpulse({x, y, z});
}

void Internals_RigidBody_AddForceAtPosition(Scene* scene, entt::entity entity,
                                            float x, float y, float z,
                                            float px, float py, float pz) {
  scene->GetComponent<RigidBodyComponent>(entity).AddForceAtPosition(
      {x, y, z}, {px, py, pz});
}

void Internals_RigidBody_AddImpulseAtPosition(Scene* scene, entt::entity entity,
                                              float x, float y, float z,
                                              float px, float py, float pz) {
  scene->GetComponent<RigidBodyComponent>(entity).AddImpulseAtPosition(
      {x, y, z}, {px, py, pz});
}

void Internals_RigidBody_AddTorque(Scene* scene, entt::entity entity, float x,
                                   float y, float z) {
  scene->GetComponent<RigidBodyComponent>(entity).AddTorque({x, y, z});
}

int32_t Internals_RigidBody_GetMotionQuality(Scene* scene,
                                             entt::entity entity) {
  return (int32_t)scene->GetComponent<RigidBodyComponent>(entity)
      .motion_quality;
}

void Internals_RigidBody_SetMotionQuality(Scene* scene, entt::entity entity,
                                          int32_t v) {
  scene->GetComponent<RigidBodyComponent>(entity).SetMotionQualityRuntime(
      (MotionQuality)v);
}

// --- Physics queries (backed by PhysicsWorld) ---
bool Internals_Physics_Raycast(Scene* scene, float ox, float oy, float oz,
                               float dx, float dy, float dz, float maxDist,
                               uint64_t ignoreEntity, uint64_t* outEntity,
                               float* outPx, float* outPy, float* outPz,
                               float* outNx, float* outNy, float* outNz,
                               float* outDist) {
  glm::vec3 origin(ox, oy, oz);
  glm::vec3 dir =
      math::Direction(glm::vec3(dx, dy, dz), glm::vec3(0.0f));
  glm::vec3 to = origin + dir * maxDist;
  entt::entity ignore = static_cast<entt::entity>(ignoreEntity);

  RaycastHit hit;
  if (scene->GetPhysicsWorld().Raycast(origin, to, hit, ignore)) {
    *outEntity = (uint64_t)hit.entity;
    *outPx = hit.point.x;
    *outPy = hit.point.y;
    *outPz = hit.point.z;
    *outNx = hit.normal.x;
    *outNy = hit.normal.y;
    *outNz = hit.normal.z;
    *outDist = hit.distance;
    return true;
  }
  return false;
}

MonoArray* Internals_Physics_OverlapBox(Scene* scene, float cx, float cy,
                                        float cz, float hx, float hy,
                                        float hz) {
  auto entities = scene->GetPhysicsWorld().OverlapBox(glm::vec3(cx, cy, cz),
                                                      glm::vec3(hx, hy, hz));

  MonoArray* arr = mono_array_new(Engine::script_manager().app_domain(),
                                  mono_get_uint64_class(), entities.size());
  for (size_t i = 0; i < entities.size(); i++) {
    mono_array_set(arr, uint64_t, i, (uint64_t)entities[i]);
  }
  return arr;
}

MonoArray* Internals_Physics_OverlapSphere(Scene* scene, float cx, float cy,
                                           float cz, float radius) {
  auto entities =
      scene->GetPhysicsWorld().OverlapSphere(glm::vec3(cx, cy, cz), radius);

  MonoArray* arr = mono_array_new(Engine::script_manager().app_domain(),
                                  mono_get_uint64_class(), entities.size());
  for (size_t i = 0; i < entities.size(); i++) {
    mono_array_set(arr, uint64_t, i, (uint64_t)entities[i]);
  }
  return arr;
}

float Internals_Physics_GetFixedTimeStep(Scene* scene) {
  return scene->GetPhysicsWorld().GetFixedTimeStep();
}

void Internals_Physics_SetFixedTimeStep(Scene* scene, float step) {
  scene->GetPhysicsWorld().SetFixedTimeStep(step);
}

int32_t Internals_Physics_GetMaxStepsPerFrame(Scene* scene) {
  return scene->GetPhysicsWorld().GetMaxStepsPerFrame();
}

void Internals_Physics_SetMaxStepsPerFrame(Scene* scene, int32_t steps) {
  scene->GetPhysicsWorld().SetMaxStepsPerFrame(steps);
}

void Internals_Physics_SetSolverIterations(Scene* scene, int32_t velocity_steps,
                                           int32_t position_steps) {
  scene->GetPhysicsWorld().SetSolverIterations(velocity_steps, position_steps);
}

int32_t Internals_Physics_GetVelocitySteps(Scene* scene) {
  return scene->GetPhysicsWorld().GetVelocitySteps();
}

int32_t Internals_Physics_GetPositionSteps(Scene* scene) {
  return scene->GetPhysicsWorld().GetPositionSteps();
}

MonoObject* CreateVector3fWithValues(float x, float y, float z) {
  MonoObject* obj = mono_object_new(Engine::script_manager().app_domain(),
                                    Engine::script_manager().vector3f_class());
  void* args[3];
  args[0] = &x;
  args[1] = &y;
  args[2] = &z;
  MonoMethod* method = mono_class_get_method_from_name(
      Engine::script_manager().vector3f_class(), ".ctor", 3);
  InvokeSafe(method, obj, args);
  return obj;
}

MonoObject* Internals_TransformComponent_GetForward(Scene* scene,
                                                    entt::entity entity) {
  auto& c = scene->GetComponent<TransformComponent>(entity);
  glm::vec3 val = c.GetForward();
  return CreateVector3fWithValues(val.x, val.y, val.z);
}

MonoObject* Internals_TransformComponent_GetBackward(Scene* scene,
                                                     entt::entity entity) {
  auto& c = scene->GetComponent<TransformComponent>(entity);
  glm::vec3 val = c.GetBackward();
  return CreateVector3fWithValues(val.x, val.y, val.z);
}

MonoObject* Internals_TransformComponent_GetLeft(Scene* scene,
                                                 entt::entity entity) {
  auto& c = scene->GetComponent<TransformComponent>(entity);
  glm::vec3 val = c.GetLeft();
  return CreateVector3fWithValues(val.x, val.y, val.z);
}

MonoObject* Internals_TransformComponent_GetRight(Scene* scene,
                                                  entt::entity entity) {
  auto& c = scene->GetComponent<TransformComponent>(entity);
  glm::vec3 val = c.GetRight();
  return CreateVector3fWithValues(val.x, val.y, val.z);
}

MonoObject* Internals_TransformComponent_GetUp(Scene* scene,
                                               entt::entity entity) {
  auto& c = scene->GetComponent<TransformComponent>(entity);
  glm::vec3 val = c.GetUp();
  return CreateVector3fWithValues(val.x, val.y, val.z);
}

MonoObject* Internals_TransformComponent_GetDown(Scene* scene,
                                                 entt::entity entity) {
  auto& c = scene->GetComponent<TransformComponent>(entity);
  glm::vec3 val = c.GetDown();
  return CreateVector3fWithValues(val.x, val.y, val.z);
}

MonoObject* Internals_TransformComponent_GetWorldPosition(Scene* scene,
                                                          entt::entity entity) {
  auto& c = scene->GetComponent<TransformComponent>(entity);
  glm::vec3 val = c.GetWorldPosition();
  return CreateVector3fWithValues(val.x, val.y, val.z);
}

MonoObject* Internals_TransformComponent_GetWorldScale(Scene* scene,
                                                       entt::entity entity) {
  auto& c = scene->GetComponent<TransformComponent>(entity);
  glm::vec3 val = c.GetWorldScale();
  return CreateVector3fWithValues(val.x, val.y, val.z);
}

MonoObject* Internals_TransformComponent_LocalToWorldDirection(
    Scene* scene, entt::entity entity, float x, float y, float z) {
  auto& c = scene->GetComponent<TransformComponent>(entity);
  glm::vec3 val = c.LocalToWorldDirection({x, y, z});
  return CreateVector3fWithValues(val.x, val.y, val.z);
}

MonoObject* Internals_TransformComponent_WorldToLocalDirection(
    Scene* scene, entt::entity entity, float x, float y, float z) {
  auto& c = scene->GetComponent<TransformComponent>(entity);
  glm::vec3 val = c.WorldToLocalDirection({x, y, z});
  return CreateVector3fWithValues(val.x, val.y, val.z);
}

MonoObject* Internals_TransformComponent_LocalToWorldPoint(Scene* scene,
                                                           entt::entity entity,
                                                           float x, float y,
                                                           float z) {
  auto& c = scene->GetComponent<TransformComponent>(entity);
  glm::vec3 val = c.LocalToWorldPoint({x, y, z});
  return CreateVector3fWithValues(val.x, val.y, val.z);
}

MonoObject* Internals_TransformComponent_WorldToLocalPoint(Scene* scene,
                                                           entt::entity entity,
                                                           float x, float y,
                                                           float z) {
  auto& c = scene->GetComponent<TransformComponent>(entity);
  glm::vec3 val = c.WorldToLocalPoint({x, y, z});
  return CreateVector3fWithValues(val.x, val.y, val.z);
}

void Internals_TransformComponent_Translate(Scene* scene, entt::entity entity,
                                            float x, float y, float z,
                                            int space) {
  auto& c = scene->GetComponent<TransformComponent>(entity);
  c.Translate({x, y, z}, static_cast<TransformComponent::Space>(space));
}

void Internals_TransformComponent_Rotate(Scene* scene, entt::entity entity,
                                         float x, float y, float z,
                                         float degrees, int space) {
  glm::vec3 axis = {x, y, z};
  if (glm::dot(axis, axis) < 1e-12f) {
    return;
  }
  auto& c = scene->GetComponent<TransformComponent>(entity);
  c.Rotate(axis, degrees, static_cast<TransformComponent::Space>(space));
}

// --- RectangleTransformComponent ---
float Internals_RectTransform_GetPositionX(Scene* s, entt::entity e) {
  return s->GetComponent<RectangleTransformComponent>(e).position.x;
}

float Internals_RectTransform_GetPositionY(Scene* s, entt::entity e) {
  return s->GetComponent<RectangleTransformComponent>(e).position.y;
}

void Internals_RectTransform_SetPositionX(Scene* s, entt::entity e, float v) {
  auto& c = s->GetComponent<RectangleTransformComponent>(e);
  c.position.x = v;
  c.MarkChanged();
}

void Internals_RectTransform_SetPositionY(Scene* s, entt::entity e, float v) {
  auto& c = s->GetComponent<RectangleTransformComponent>(e);
  c.position.y = v;
  c.MarkChanged();
}

float Internals_RectTransform_GetRotation(Scene* s, entt::entity e) {
  return s->GetComponent<RectangleTransformComponent>(e).rotation;
}

void Internals_RectTransform_SetRotation(Scene* s, entt::entity e, float v) {
  auto& c = s->GetComponent<RectangleTransformComponent>(e);
  c.rotation = v;
  c.MarkChanged();
}

float Internals_RectTransform_GetSizeX(Scene* s, entt::entity e) {
  return s->GetComponent<RectangleTransformComponent>(e).size.x;
}

float Internals_RectTransform_GetSizeY(Scene* s, entt::entity e) {
  return s->GetComponent<RectangleTransformComponent>(e).size.y;
}

void Internals_RectTransform_SetSizeX(Scene* s, entt::entity e, float v) {
  auto& c = s->GetComponent<RectangleTransformComponent>(e);
  c.size.x = v;
  c.MarkChanged();
}

void Internals_RectTransform_SetSizeY(Scene* s, entt::entity e, float v) {
  auto& c = s->GetComponent<RectangleTransformComponent>(e);
  c.size.y = v;
  c.MarkChanged();
}

float Internals_RectTransform_GetScaleX(Scene* s, entt::entity e) {
  return s->GetComponent<RectangleTransformComponent>(e).scale.x;
}

float Internals_RectTransform_GetScaleY(Scene* s, entt::entity e) {
  return s->GetComponent<RectangleTransformComponent>(e).scale.y;
}

void Internals_RectTransform_SetScaleX(Scene* s, entt::entity e, float v) {
  auto& c = s->GetComponent<RectangleTransformComponent>(e);
  c.scale.x = v;
  c.MarkChanged();
}

void Internals_RectTransform_SetScaleY(Scene* s, entt::entity e, float v) {
  auto& c = s->GetComponent<RectangleTransformComponent>(e);
  c.scale.y = v;
  c.MarkChanged();
}

int32_t Internals_RectTransform_GetAnchor(Scene* s, entt::entity e) {
  return static_cast<int32_t>(
      s->GetComponent<RectangleTransformComponent>(e).anchor);
}

void Internals_RectTransform_SetAnchor(Scene* s, entt::entity e, int32_t v) {
  auto& c = s->GetComponent<RectangleTransformComponent>(e);
  c.anchor = static_cast<AnchorPreset>(v);
  c.MarkChanged();
}

int32_t Internals_RectTransform_GetPivot(Scene* s, entt::entity e) {
  return static_cast<int32_t>(
      s->GetComponent<RectangleTransformComponent>(e).pivot);
}

void Internals_RectTransform_SetPivot(Scene* s, entt::entity e, int32_t v) {
  auto& c = s->GetComponent<RectangleTransformComponent>(e);
  c.pivot = static_cast<AnchorPreset>(v);
  c.MarkChanged();
}

int32_t Internals_RectTransform_GetSizeModeX(Scene* s, entt::entity e) {
  return static_cast<int32_t>(
      s->GetComponent<RectangleTransformComponent>(e).size_mode_x);
}

void Internals_RectTransform_SetSizeModeX(Scene* s, entt::entity e, int32_t v) {
  auto& c = s->GetComponent<RectangleTransformComponent>(e);
  c.size_mode_x = static_cast<SizeMode>(v);
  c.MarkChanged();
}

int32_t Internals_RectTransform_GetSizeModeY(Scene* s, entt::entity e) {
  return static_cast<int32_t>(
      s->GetComponent<RectangleTransformComponent>(e).size_mode_y);
}

void Internals_RectTransform_SetSizeModeY(Scene* s, entt::entity e, int32_t v) {
  auto& c = s->GetComponent<RectangleTransformComponent>(e);
  c.size_mode_y = static_cast<SizeMode>(v);
  c.MarkChanged();
}

float Internals_RectTransform_GetPaddingLeft(Scene* s, entt::entity e) {
  return s->GetComponent<RectangleTransformComponent>(e).padding.x;
}

float Internals_RectTransform_GetPaddingTop(Scene* s, entt::entity e) {
  return s->GetComponent<RectangleTransformComponent>(e).padding.y;
}

float Internals_RectTransform_GetPaddingRight(Scene* s, entt::entity e) {
  return s->GetComponent<RectangleTransformComponent>(e).padding.z;
}

float Internals_RectTransform_GetPaddingBottom(Scene* s, entt::entity e) {
  return s->GetComponent<RectangleTransformComponent>(e).padding.w;
}

void Internals_RectTransform_SetPaddingLeft(Scene* s, entt::entity e, float v) {
  auto& c = s->GetComponent<RectangleTransformComponent>(e);
  c.padding.x = v;
  c.MarkChanged();
}

void Internals_RectTransform_SetPaddingTop(Scene* s, entt::entity e, float v) {
  auto& c = s->GetComponent<RectangleTransformComponent>(e);
  c.padding.y = v;
  c.MarkChanged();
}

void Internals_RectTransform_SetPaddingRight(Scene* s, entt::entity e,
                                             float v) {
  auto& c = s->GetComponent<RectangleTransformComponent>(e);
  c.padding.z = v;
  c.MarkChanged();
}

void Internals_RectTransform_SetPaddingBottom(Scene* s, entt::entity e,
                                              float v) {
  auto& c = s->GetComponent<RectangleTransformComponent>(e);
  c.padding.w = v;
  c.MarkChanged();
}

float Internals_RectTransform_GetComputedPositionX(Scene* s, entt::entity e) {
  return s->GetComponent<RectangleTransformComponent>(e).computed_position.x;
}

float Internals_RectTransform_GetComputedPositionY(Scene* s, entt::entity e) {
  return s->GetComponent<RectangleTransformComponent>(e).computed_position.y;
}

float Internals_RectTransform_GetComputedSizeX(Scene* s, entt::entity e) {
  return s->GetComponent<RectangleTransformComponent>(e).computed_size.x;
}

float Internals_RectTransform_GetComputedSizeY(Scene* s, entt::entity e) {
  return s->GetComponent<RectangleTransformComponent>(e).computed_size.y;
}

// --- CanvasComponent ---
int32_t Internals_Canvas_GetDirection(Scene* s, entt::entity e) {
  return static_cast<int32_t>(s->GetComponent<CanvasComponent>(e).direction);
}

void Internals_Canvas_SetDirection(Scene* s, entt::entity e, int32_t v) {
  s->GetComponent<CanvasComponent>(e).direction =
      static_cast<LayoutDirection>(v);
}

int32_t Internals_Canvas_GetAlignment(Scene* s, entt::entity e) {
  return static_cast<int32_t>(s->GetComponent<CanvasComponent>(e).alignment);
}

void Internals_Canvas_SetAlignment(Scene* s, entt::entity e, int32_t v) {
  s->GetComponent<CanvasComponent>(e).alignment =
      static_cast<ChildAlignment>(v);
}

float Internals_Canvas_GetSpacing(Scene* s, entt::entity e) {
  return s->GetComponent<CanvasComponent>(e).spacing;
}

void Internals_Canvas_SetSpacing(Scene* s, entt::entity e, float v) {
  s->GetComponent<CanvasComponent>(e).spacing = v;
}

int32_t Internals_Canvas_GetSortOrder(Scene* s, entt::entity e) {
  return s->GetComponent<CanvasComponent>(e).sort_order;
}

void Internals_Canvas_SetSortOrder(Scene* s, entt::entity e, int32_t v) {
  s->GetComponent<CanvasComponent>(e).sort_order = v;
}

// --- AnimatorComponent ---

#define GET_ANIMATOR_OR_RETURN(scene_ptr, entity_id, retval) \
  VALIDATE_SCENE_OR_RETURN(scene_ptr, entity_id, retval);    \
  if (!scene->HasComponent<AnimatorComponent>(handle))       \
    return retval;                                           \
  auto& animator = scene->GetComponent<AnimatorComponent>(handle)

void Internals_Animator_SetBool(uint64_t sp, uint64_t eid, MonoString* name,
                                bool value) {
  GET_ANIMATOR_OR_RETURN(sp, eid, );
  animator.player.SetBool(ToString(name), value);
}

void Internals_Animator_SetInt(uint64_t sp, uint64_t eid, MonoString* name,
                               int value) {
  GET_ANIMATOR_OR_RETURN(sp, eid, );
  animator.player.SetInt(ToString(name), value);
}

void Internals_Animator_SetFloat(uint64_t sp, uint64_t eid, MonoString* name,
                                 float value) {
  GET_ANIMATOR_OR_RETURN(sp, eid, );
  animator.player.SetFloat(ToString(name), value);
}

void Internals_Animator_SetTrigger(uint64_t sp, uint64_t eid,
                                   MonoString* name) {
  GET_ANIMATOR_OR_RETURN(sp, eid, );
  animator.player.SetTrigger(ToString(name));
}

bool Internals_Animator_GetBool(uint64_t sp, uint64_t eid, MonoString* name) {
  GET_ANIMATOR_OR_RETURN(sp, eid, false);
  return animator.player.GetBool(ToString(name));
}

int Internals_Animator_GetInt(uint64_t sp, uint64_t eid, MonoString* name) {
  GET_ANIMATOR_OR_RETURN(sp, eid, 0);
  return animator.player.GetInt(ToString(name));
}

float Internals_Animator_GetFloat(uint64_t sp, uint64_t eid, MonoString* name) {
  GET_ANIMATOR_OR_RETURN(sp, eid, 0.0f);
  return animator.player.GetFloat(ToString(name));
}

void Internals_Animator_Play(uint64_t sp, uint64_t eid, MonoString* state,
                             float blend, MonoString* layer) {
  GET_ANIMATOR_OR_RETURN(sp, eid, );
  animator.player.Play(ToString(state), blend, ToString(layer));
}

// The place of a layer in the controller, the first one without a name.
static size_t FindLayer(const AnimationPlayer& player, MonoString* name) {
  std::string wanted = ToString(name);
  if (wanted.empty() || !player.controller()) {
    return 0;
  }
  return static_cast<size_t>(player.controller()->FindLayer(wanted));
}

MonoString* Internals_Animator_GetState(uint64_t sp, uint64_t eid,
                                        MonoString* layer) {
  MonoDomain* domain = Engine::script_manager().app_domain();
  GET_ANIMATOR_OR_RETURN(sp, eid, mono_string_new(domain, ""));
  std::string state =
      animator.player.CurrentState(FindLayer(animator.player, layer));
  return mono_string_new(domain, state.c_str());
}

float Internals_Animator_GetStateTime(uint64_t sp, uint64_t eid,
                                      MonoString* layer) {
  GET_ANIMATOR_OR_RETURN(sp, eid, 0.0f);
  return animator.player.StateTime(FindLayer(animator.player, layer));
}

bool Internals_Animator_GetIsPlaying(uint64_t sp, uint64_t eid) {
  GET_ANIMATOR_OR_RETURN(sp, eid, false);
  return animator.playing;
}

void Internals_Animator_SetIsPlaying(uint64_t sp, uint64_t eid, bool value) {
  GET_ANIMATOR_OR_RETURN(sp, eid, );
  animator.playing = value;
}

float Internals_Animator_GetSpeed(uint64_t sp, uint64_t eid) {
  GET_ANIMATOR_OR_RETURN(sp, eid, 0.0f);
  return animator.playback_speed;
}

void Internals_Animator_SetSpeed(uint64_t sp, uint64_t eid, float value) {
  GET_ANIMATOR_OR_RETURN(sp, eid, );
  animator.playback_speed = value;
}

#undef GET_ANIMATOR_OR_RETURN

void Internals_Animator_SetReachTarget(uint64_t sp, uint64_t eid,
                                       MonoString* name, float x, float y,
                                       float z, float pitch, float yaw,
                                       float roll, bool turns, float weight) {
  VALIDATE_SCENE_OR_RETURN(sp, eid, );
  if (SkeletalAnimRuntime* skel = AnimationSystem::EnsureSkeletalRuntime(
          scene->GetRegistry(), handle)) {
    ReachTarget target{ToString(name), {x, y, z}, std::nullopt, weight};
    if (turns) {
      target.rotation = math::EulerToQuat({pitch, yaw, roll});
    }
    skel->SetReachTarget(target);
  }
}

void Internals_Animator_ClearReachTarget(uint64_t sp, uint64_t eid,
                                         MonoString* name) {
  VALIDATE_SCENE_OR_RETURN(sp, eid, );
  if (auto* skel = scene->GetRegistry().try_get<SkeletalAnimRuntime>(handle)) {
    skel->ClearReachTarget(ToString(name));
  }
}

// --- BoneAttachmentComponent ---

MonoString* Internals_BoneAttachment_GetBone(uint64_t sp, uint64_t eid) {
  MonoDomain* domain = Engine::script_manager().app_domain();
  VALIDATE_SCENE_OR_RETURN(sp, eid, mono_string_new(domain, ""));
  auto* attachment =
      scene->GetRegistry().try_get<BoneAttachmentComponent>(handle);
  return mono_string_new(domain, attachment ? attachment->bone.c_str() : "");
}

void Internals_BoneAttachment_SetBone(uint64_t sp, uint64_t eid,
                                      MonoString* bone) {
  VALIDATE_SCENE_OR_RETURN(sp, eid, );
  if (auto* attachment =
          scene->GetRegistry().try_get<BoneAttachmentComponent>(handle)) {
    attachment->bone = ToString(bone);
  }
}

// --- Bone rotations from scripts ---

// The index a script names a bone by: its node in the model the rig plays.
int Internals_Animator_GetBoneIndex(uint64_t sp, uint64_t eid,
                                    MonoString* name) {
  VALIDATE_SCENE_OR_RETURN(sp, eid, -1);
  if (!name) {
    return -1;
  }
  SkeletalAnimRuntime* skel =
      AnimationSystem::EnsureSkeletalRuntime(scene->GetRegistry(), handle);
  if (!skel) {
    return -1;
  }
  auto model =
      Engine::asset_manager().GetOrStartLoad<Model>(skel->model_handle);
  if (!model) {
    return -1;
  }
  char* cname = mono_string_to_utf8(name);
  int32_t node = model->node_hierarchy.FindNode(cname);
  mono_free(cname);
  return node;
}

void Internals_Animator_SetBoneRotation(uint64_t sp, uint64_t eid, int bone,
                                        float x, float y, float z,
                                        float weight) {
  VALIDATE_SCENE_OR_RETURN(sp, eid, );
  if (SkeletalAnimRuntime* skel = AnimationSystem::EnsureSkeletalRuntime(
          scene->GetRegistry(), handle)) {
    skel->SetBoneOverride(bone, math::EulerToQuat({x, y, z}), weight);
  }
}

// Several bones in one call: three angles per bone, and a weight per bone
// or none for full weight.
void Internals_Animator_SetBoneRotations(uint64_t sp, uint64_t eid,
                                         MonoArray* bones, MonoArray* angles,
                                         MonoArray* weights) {
  VALIDATE_SCENE_OR_RETURN(sp, eid, );
  if (!bones || !angles) {
    return;
  }
  SkeletalAnimRuntime* skel =
      AnimationSystem::EnsureSkeletalRuntime(scene->GetRegistry(), handle);
  if (!skel) {
    return;
  }
  size_t count =
      std::min<size_t>(mono_array_length(bones), mono_array_length(angles) / 3);
  size_t weight_count = weights ? mono_array_length(weights) : 0;
  for (size_t i = 0; i < count; i++) {
    glm::vec3 degrees = {mono_array_get(angles, float, i * 3),
                         mono_array_get(angles, float, i * 3 + 1),
                         mono_array_get(angles, float, i * 3 + 2)};
    float weight = i < weight_count ? mono_array_get(weights, float, i) : 1.0f;
    skel->SetBoneOverride(mono_array_get(bones, int32_t, i),
                          math::EulerToQuat(degrees), weight);
  }
}

// A negative bone clears them all.
void Internals_Animator_ClearBoneRotation(uint64_t sp, uint64_t eid, int bone) {
  VALIDATE_SCENE_OR_RETURN(sp, eid, );
  auto* skel = scene->GetRegistry().try_get<SkeletalAnimRuntime>(handle);
  if (!skel) {
    return;
  }
  if (bone < 0) {
    skel->ClearBoneOverrides();
  } else {
    skel->ClearBoneOverride(bone);
  }
}

// SceneManager internal calls
void Internals_SceneManager_LoadScene(MonoString* scene, int mode) {
  Engine::scene_manager().LoadScene(ReadAssetHandle(scene),
                                    static_cast<LoadSceneMode>(mode));
}

void Internals_SceneManager_LoadSceneAsync(MonoString* scene, int mode) {
  Engine::scene_manager().LoadSceneAsync(ReadAssetHandle(scene),
                                         static_cast<LoadSceneMode>(mode));
}

void Internals_SceneManager_LoadSceneWithLoading(MonoString* target,
                                                 MonoString* loading) {
  Engine::scene_manager().LoadSceneWithLoading(ReadAssetHandle(target),
                                               ReadAssetHandle(loading));
}

float Internals_SceneManager_GetLoadProgress() {
  return Engine::scene_manager().GetLoadProgress();
}

int Internals_SceneManager_GetPendingAssetLoads() {
  return static_cast<int>(Engine::asset_manager().GetPendingLoads());
}

bool Internals_SceneManager_IsSceneReady() {
  return Engine::scene_manager().IsSceneReady();
}

void Internals_SceneManager_ActivateLoadedScene() {
  Engine::scene_manager().ActivateLoadedScene();
}

// todo replace pointers with SceneHandle instead
// so we can know if its valid or not
MonoObject* Internals_Prefab_Instantiate(uint64_t scene_ptr,
                                         MonoString* handle_str) {
  if (scene_ptr == 0) {
    return nullptr;
  }
  Scene* scene = reinterpret_cast<Scene*>(scene_ptr);
  char* cstr = mono_string_to_utf8(handle_str);
  AssetHandle handle = AssetHandle::FromString(cstr);
  mono_free(cstr);

  Entity entity = Prefab::Instantiate(*scene, handle);
  if (!entity) {
    return nullptr;
  }
  return Engine::script_manager().CreateCSharpEntity(scene, entity.handle());
}

void Internals_SceneManager_UnloadScene(uint64_t scene_ptr) {
  Engine::scene_manager().UnloadScene(reinterpret_cast<Scene*>(scene_ptr));
}

int Internals_SceneManager_GetLoadedSceneCount() {
  return static_cast<int>(Engine::scene_manager().GetLoadedScenes().size());
}

uint64_t Internals_SceneManager_GetLoadedScene(int index) {
  auto& scenes = Engine::scene_manager().GetLoadedScenes();
  if (index < 0 || index >= static_cast<int>(scenes.size())) {
    return 0;
  }
  return reinterpret_cast<uint64_t>(scenes[index].get());
}

uint64_t Internals_SceneManager_FindScene(MonoString* scene) {
  return reinterpret_cast<uint64_t>(
      Engine::scene_manager().FindScene(ReadAssetHandle(scene)));
}

MonoString* Internals_Scene_GetName(uint64_t scene_ptr) {
  if (scene_ptr == 0) {
    return nullptr;
  }
  Scene* scene = reinterpret_cast<Scene*>(scene_ptr);
  return mono_string_new(mono_domain_get(), scene->GetName().c_str());
}

MonoObject* Internals_SceneManager_MoveEntityToScene(uint64_t scene_ptr,
                                                     uint64_t entity_id,
                                                     uint64_t target_scene_ptr,
                                                     bool move_children) {
  if (scene_ptr == 0 || target_scene_ptr == 0) {
    return nullptr;
  }
  Scene* source = reinterpret_cast<Scene*>(scene_ptr);
  Scene* target = reinterpret_cast<Scene*>(target_scene_ptr);
  entt::entity handle = static_cast<entt::entity>(entity_id);
  Entity entity{handle, source};
  Entity new_entity =
      Engine::scene_manager().MoveEntityToScene(entity, target, move_children);
  if (!new_entity) {
    return nullptr;
  }
  return Engine::script_manager().CreateCSharpEntity(target,
                                                     new_entity.handle());
}

// Commands whose callback is in the domain of the scripts.
static std::set<std::string> script_commands;

void UnregisterScriptCommands() {
  for (const std::string& name : script_commands) {
    DeveloperConsole::Get().Unregister(name);
  }
  script_commands.clear();
}

// Console. C# passes each parameter as parallel arrays:
// (name, type [ParamType enum as int], optional, default_tokens).
void Internals_ConsoleManager_RegisterCommand(MonoString* name,
                                              MonoString* description,
                                              MonoArray* param_names,
                                              MonoArray* param_types,
                                              MonoArray* param_optionals,
                                              MonoArray* param_defaults,
                                              int flags,
                                              MonoObject* callback) {
  char* name_cstr = mono_string_to_utf8(name);
  char* desc_cstr = mono_string_to_utf8(description);
  std::string name_str = name_cstr;
  std::string desc_str = desc_cstr;
  mono_free(name_cstr);
  mono_free(desc_cstr);

  std::vector<Param> params;
  const uintptr_t count = param_names ? mono_array_length(param_names) : 0;
  params.reserve(count);
  for (uintptr_t i = 0; i < count; i++) {
    Param p;
    MonoString* pn = mono_array_get(param_names, MonoString*, i);
    MonoString* pd = mono_array_get(param_defaults, MonoString*, i);
    char* pn_c = mono_string_to_utf8(pn);
    char* pd_c = mono_string_to_utf8(pd);
    p.name = pn_c;
    p.default_tokens = pd_c;
    mono_free(pn_c);
    mono_free(pd_c);
    p.type = static_cast<ParamType>(mono_array_get(param_types, int, i));
    p.optional = mono_array_get(param_optionals, uint8_t, i) != 0;
    params.push_back(std::move(p));
  }

  uint32_t gc_handle = mono_gchandle_new(callback, true);

  script_commands.insert(name_str);
  DeveloperConsole::Get().Register(
      name_str, desc_str, std::move(params),
      [gc_handle](const CommandContext& ctx) {
        MonoObject* delegate = mono_gchandle_get_target(gc_handle);
        if (!delegate) {
          return;
        }
        // Opaque context handle; C# calls back into typed getters with it.
        const CommandContext* ctx_ptr = &ctx;
        void* invoke_args[1] = {&ctx_ptr};
        MonoMethod* invoke_method =
            mono_get_delegate_invoke(mono_object_get_class(delegate));
        InvokeSafe(invoke_method, delegate, invoke_args, nullptr);
      },
      static_cast<uint8_t>(flags));
}

bool Internals_ConsoleManager_GetCheats() {
  return DeveloperConsole::Get().cheats();
}

void Internals_ConsoleManager_SetCheats(bool enabled) {
  DeveloperConsole::Get().SetCheats(enabled);
}

bool Internals_ConsoleManager_GetCheatsUsed() {
  return DeveloperConsole::Get().cheats_used();
}

void Internals_ConsoleManager_ResetCheats() {
  DeveloperConsole::Get().ResetCheats();
}

// CommandContext bindings. The `ctx` pointer is only valid for the
// duration of the C# Action it was passed to.

int Internals_CommandContext_Int(CommandContext* ctx, MonoString* name) {
  if (!ctx) return 0;
  char* c = mono_string_to_utf8(name);
  int v = ctx->Int(c);
  mono_free(c);
  return v;
}

float Internals_CommandContext_Float(CommandContext* ctx, MonoString* name) {
  if (!ctx) return 0.0f;
  char* c = mono_string_to_utf8(name);
  float v = ctx->Float(c);
  mono_free(c);
  return v;
}

bool Internals_CommandContext_Bool(CommandContext* ctx, MonoString* name) {
  if (!ctx) return false;
  char* c = mono_string_to_utf8(name);
  bool v = ctx->Bool(c);
  mono_free(c);
  return v;
}

MonoString* Internals_CommandContext_String(CommandContext* ctx,
                                            MonoString* name) {
  if (!ctx) return mono_string_new(mono_domain_get(), "");
  char* c = mono_string_to_utf8(name);
  const std::string& s = ctx->String(c);
  mono_free(c);
  return mono_string_new(mono_domain_get(), s.c_str());
}

void Internals_CommandContext_Vec2(CommandContext* ctx, MonoString* name,
                                   float* out_x, float* out_y) {
  if (!ctx || !out_x || !out_y) return;
  char* c = mono_string_to_utf8(name);
  glm::vec2 v = ctx->Vec2(c);
  *out_x = v.x;
  *out_y = v.y;
  mono_free(c);
}

void Internals_CommandContext_Vec3(CommandContext* ctx, MonoString* name,
                                   float* out_x, float* out_y, float* out_z) {
  if (!ctx || !out_x || !out_y || !out_z) return;
  char* c = mono_string_to_utf8(name);
  glm::vec3 v = ctx->Vec3(c);
  *out_x = v.x;
  *out_y = v.y;
  *out_z = v.z;
  mono_free(c);
}

void Internals_CommandContext_Vec4(CommandContext* ctx, MonoString* name,
                                   float* out_x, float* out_y, float* out_z,
                                   float* out_w) {
  if (!ctx || !out_x || !out_y || !out_z || !out_w) return;
  char* c = mono_string_to_utf8(name);
  glm::vec4 v = ctx->Vec4(c);
  *out_x = v.x;
  *out_y = v.y;
  *out_z = v.z;
  *out_w = v.w;
  mono_free(c);
}

bool Internals_CommandContext_Has(CommandContext* ctx, MonoString* name) {
  if (!ctx) return false;
  char* c = mono_string_to_utf8(name);
  bool v = ctx->Has(c);
  mono_free(c);
  return v;
}

void Internals_ConsoleManager_UnregisterCommand(MonoString* name) {
  char* cstr = mono_string_to_utf8(name);
  DeveloperConsole::Get().Unregister(cstr);
  mono_free(cstr);
}

void Internals_ConsoleManager_Execute(MonoString* command_line) {
  char* cstr = mono_string_to_utf8(command_line);
  DeveloperConsole::Get().Execute(cstr);
  mono_free(cstr);
}

void Internals_Debug_Log(MonoString* message) {
  char* cstr = mono_string_to_utf8(message);
  DCON_LOG_INFO("{}", cstr);
  mono_free(cstr);
}

void Internals_Debug_LogWarning(MonoString* message) {
  char* cstr = mono_string_to_utf8(message);
  DCON_LOG_WARN("{}", cstr);
  mono_free(cstr);
}

void Internals_Debug_LogError(MonoString* message) {
  char* cstr = mono_string_to_utf8(message);
  DCON_LOG_ERROR("{}", cstr);
  mono_free(cstr);
}

// --- UIDocumentComponent bindings ---

#define GET_UI_DOC_OR_RETURN(scene_ptr, entity_id, retval)         \
  VALIDATE_SCENE_OR_RETURN(scene_ptr, entity_id, retval);          \
  if (!scene->HasComponent<UIDocumentComponent>(handle))           \
    return retval;                                                 \
  [[maybe_unused]] auto& ui_doc =                                  \
      scene->GetComponent<UIDocumentComponent>(handle);            \
  /* A script can be here before the document's first frame. */    \
  [[maybe_unused]] auto* ui_rt =                                   \
      &scene->GetRegistry().get_or_emplace<UIDocumentRuntime>(handle)

void Internals_UIDocument_SetInt(uint64_t scene_ptr, uint64_t entity_id,
                                 MonoString* name, int value) {
  GET_UI_DOC_OR_RETURN(scene_ptr, entity_id, );
  char* cname = mono_string_to_utf8(name);
  ui_rt->data_model.SetInt(cname, value);
  mono_free(cname);
}

int Internals_UIDocument_GetInt(uint64_t scene_ptr, uint64_t entity_id,
                                MonoString* name) {
  GET_UI_DOC_OR_RETURN(scene_ptr, entity_id, 0);
  char* cname = mono_string_to_utf8(name);
  int result = ui_rt->data_model.GetInt(cname);
  mono_free(cname);
  return result;
}

void Internals_UIDocument_SetFloat(uint64_t scene_ptr, uint64_t entity_id,
                                   MonoString* name, float value) {
  GET_UI_DOC_OR_RETURN(scene_ptr, entity_id, );
  char* cname = mono_string_to_utf8(name);
  ui_rt->data_model.SetFloat(cname, value);
  mono_free(cname);
}

float Internals_UIDocument_GetFloat(uint64_t scene_ptr, uint64_t entity_id,
                                    MonoString* name) {
  GET_UI_DOC_OR_RETURN(scene_ptr, entity_id, 0.0f);
  char* cname = mono_string_to_utf8(name);
  float result = ui_rt->data_model.GetFloat(cname);
  mono_free(cname);
  return result;
}

void Internals_UIDocument_SetString(uint64_t scene_ptr, uint64_t entity_id,
                                    MonoString* name, MonoString* value) {
  GET_UI_DOC_OR_RETURN(scene_ptr, entity_id, );
  char* cname = mono_string_to_utf8(name);
  char* cvalue = mono_string_to_utf8(value);
  ui_rt->data_model.SetString(cname, cvalue);
  mono_free(cname);
  mono_free(cvalue);
}

MonoString* Internals_UIDocument_GetString(uint64_t scene_ptr,
                                           uint64_t entity_id,
                                           MonoString* name) {
  GET_UI_DOC_OR_RETURN(scene_ptr, entity_id,
                       mono_string_new(mono_domain_get(), ""));
  char* cname = mono_string_to_utf8(name);
  std::string result = ui_rt->data_model.GetString(cname);
  mono_free(cname);
  return mono_string_new(mono_domain_get(), result.c_str());
}

void Internals_UIDocument_SetBool(uint64_t scene_ptr, uint64_t entity_id,
                                  MonoString* name, bool value) {
  GET_UI_DOC_OR_RETURN(scene_ptr, entity_id, );
  char* cname = mono_string_to_utf8(name);
  ui_rt->data_model.SetBool(cname, value);
  mono_free(cname);
}

bool Internals_UIDocument_GetBool(uint64_t scene_ptr, uint64_t entity_id,
                                  MonoString* name) {
  GET_UI_DOC_OR_RETURN(scene_ptr, entity_id, false);
  char* cname = mono_string_to_utf8(name);
  bool result = ui_rt->data_model.GetBool(cname);
  mono_free(cname);
  return result;
}

void Internals_UIDocument_SetVisible(uint64_t scene_ptr, uint64_t entity_id,
                                     bool visible) {
  GET_UI_DOC_OR_RETURN(scene_ptr, entity_id, );
  ui_doc.visible = visible;
}

bool Internals_UIDocument_GetVisible(uint64_t scene_ptr, uint64_t entity_id) {
  GET_UI_DOC_OR_RETURN(scene_ptr, entity_id, false);
  return ui_doc.visible;
}

// --- Settings bindings ---

// Graphics
// The render options scripts read and change. A headless run has no
// renderer: it gets a set of its own, which keeps what scripts put in it
// and which nothing draws with.
static RendererOptions& RenderOptions() {
  static RendererOptions headless_options;
  auto renderer = Engine::renderer();
  return renderer ? renderer->options() : headless_options;
}

bool Internals_Settings_GetVSync() {
  return RenderOptions().vsync;
}

void Internals_Settings_SetVSync(bool value) {
  RenderOptions().vsync = value;
}

bool Internals_Settings_GetSSAO() {
  return RenderOptions().ssao_enabled;
}

void Internals_Settings_SetSSAO(bool value) {
  RenderOptions().ssao_enabled = value;
}

bool Internals_Settings_GetReflections() {
  return RenderOptions().reflections_enabled;
}

void Internals_Settings_SetReflections(bool value) {
  RenderOptions().reflections_enabled = value;
}

bool Internals_Settings_GetParticleLights() {
  return RenderOptions().particle_lights_enabled;
}

void Internals_Settings_SetParticleLights(bool value) {
  RenderOptions().particle_lights_enabled = value;
}

bool Internals_Settings_GetBloom() {
  return RenderOptions().bloom_enabled;
}

void Internals_Settings_SetBloom(bool value) {
  RenderOptions().bloom_enabled = value;
}

bool Internals_Settings_GetMotionBlur() {
  return RenderOptions().motion_blur_enabled;
}

void Internals_Settings_SetMotionBlur(bool value) {
  RenderOptions().motion_blur_enabled = value;
}

bool Internals_Settings_GetShadows() {
  return RenderOptions().shadows_enabled;
}

void Internals_Settings_SetShadows(bool value) {
  RenderOptions().shadows_enabled = value;
}

bool Internals_Settings_GetRTShadows() {
  return RenderOptions().rt_shadows_enabled;
}

void Internals_Settings_SetRTShadows(bool value) {
  RenderOptions().rt_shadows_enabled = value;
}

bool Internals_Settings_IsMobile() {
  return Engine::app().is_mobile();
}

bool Internals_Settings_IsRTSupported() {
  auto renderer = Engine::renderer();
  return renderer && renderer->IsRayTracingSupported();
}

int Internals_Settings_GetAAMode() {
  return static_cast<int>(RenderOptions().aa_mode.Get());
}

void Internals_Settings_SetAAMode(int mode) {
  RenderOptions().aa_mode = static_cast<AntiAliasingMode>(mode);
}

float Internals_Settings_GetBloomIntensity() {
  return RenderOptions().bloom_intensity;
}

void Internals_Settings_SetBloomIntensity(float value) {
  RenderOptions().bloom_intensity = value;
}

float Internals_Settings_GetMotionBlurStrength() {
  return RenderOptions().motion_blur_strength;
}

void Internals_Settings_SetMotionBlurStrength(float value) {
  RenderOptions().motion_blur_strength = value;
}

// Audio
float Internals_Settings_GetMasterVolume() {
  return Engine::audio().GetMasterVolume();
}

void Internals_Settings_SetMasterVolume(float value) {
  Engine::audio().SetMasterVolume(value);
}

float Internals_Settings_GetMusicVolume() {
  return Engine::audio().GetMusicVolume();
}

void Internals_Settings_SetMusicVolume(float value) {
  Engine::audio().SetMusicVolume(value);
}

float Internals_Settings_GetSFXVolume() {
  return Engine::audio().GetSFXVolume();
}

void Internals_Settings_SetSFXVolume(float value) {
  Engine::audio().SetSFXVolume(value);
}

int Internals_Settings_GetShadowQuality() {
  int res = RenderOptions().shadow_map_resolution;
  if (res >= 4096) {
    return 3;
  }
  if (res >= 2048) {
    return 2;
  }
  if (res >= 1024) {
    return 1;
  }
  return 0;
}

void Internals_Settings_SetShadowQuality(int quality) {
  int res = 512;
  switch (quality) {
    case 1:
      res = 1024;
      break;
    case 2:
      res = 2048;
      break;
    case 3:
      res = 4096;
      break;
  }
  RenderOptions().shadow_map_resolution = res;
}

int Internals_Settings_GetAnisotropicFiltering() {
  return RenderOptions().anisotropic_filtering;
}

void Internals_Settings_SetAnisotropicFiltering(int value) {
  RenderOptions().anisotropic_filtering = value;
}

int Internals_Settings_GetTextureQuality() {
  return RenderOptions().texture_quality;
}

void Internals_Settings_SetTextureQuality(int value) {
  RenderOptions().texture_quality = std::max(value, 0);
}

int Internals_Settings_GetCharacterTextureQuality() {
  return RenderOptions().character_texture_quality;
}

void Internals_Settings_SetCharacterTextureQuality(int value) {
  RenderOptions().character_texture_quality = std::max(value, 0);
}

float Internals_Settings_GetRenderScale() {
  return RenderOptions().render_scale;
}

void Internals_Settings_SetRenderScale(float value) {
  RenderOptions().render_scale = value;
}

float Internals_Settings_GetLodPixelError() {
  return RenderOptions().lod_pixel_error;
}

void Internals_Settings_SetLodPixelError(float value) {
  RenderOptions().lod_pixel_error = std::max(value, 0.0f);
}

int Internals_Settings_GetFog() {
  return RenderOptions().fog_quality;
}

void Internals_Settings_SetFog(int value) {
  RenderOptions().fog_quality = glm::clamp(value, 0, 2);
}

int Internals_Settings_GetFrameLimit() {
  return static_cast<int>(Engine::app().GetMaxFPS());
}

void Internals_Settings_SetFrameLimit(int value) {
  Engine::app().SetMaxFPS(static_cast<float>(std::max(value, 0)));
}

// The window belongs to the editor while a game is played in it, and a
// headless run has none.
static AppWindow* GameWindow() {
  return Engine::properties().editor_enabled ? nullptr : Engine::window().get();
}

int Internals_Settings_GetWindowMode() {
  AppWindow* window = GameWindow();
  return window && window->IsFullscreen() ? 1 : 0;
}

void Internals_Settings_SetWindowMode(int mode) {
  if (AppWindow* window = GameWindow()) {
    window->SetFullscreen(mode == 1);
  }
}

void Internals_Settings_ApplyPreset(int preset) {
  ApplyQualityPreset(RenderOptions(), static_cast<QualityPreset>(preset));
}

int Internals_Settings_GetRecommendedPreset() {
  auto renderer = Engine::renderer();
  if (!renderer) {
    return static_cast<int>(QualityPreset::High);
  }
  return static_cast<int>(RecommendQualityPreset(
      renderer->GetPhysicalDeviceProperties().deviceType,
      renderer->GetDeviceMemorySize()));
}

// --- Network bindings ---

bool Internals_Network_StartServer(MonoString* ip, int port) {
  char* cip = mono_string_to_utf8(ip);
  NetworkServerConfig config;
  config.bind_ip = cip;
  config.port = static_cast<uint16_t>(port);
  mono_free(cip);
  return Engine::network().StartServer(config);
}

void Internals_Network_StopServer() {
  Engine::network().StopServer();
}

bool Internals_Network_ConnectToServer(MonoString* ip, int port) {
  char* cip = mono_string_to_utf8(ip);
  NetworkClientConfig config;
  config.server_ip = cip;
  config.port = static_cast<uint16_t>(port);
  mono_free(cip);
  return Engine::network().ConnectToServer(config);
}

void Internals_Network_Disconnect() {
  Engine::network().Disconnect();
}

bool Internals_Network_IsServer() {
  return Engine::network().is_server();
}

bool Internals_Network_IsClient() {
  return Engine::network().is_client();
}

bool Internals_Network_IsConnected() {
  return Engine::network().is_connected();
}

int Internals_Network_GetRole() {
  return static_cast<int>(Engine::network().role());
}

void Internals_Network_SetTickRate(int ticks_per_second) {
  Engine::network().SetTickRate(ticks_per_second);
}

int Internals_Network_GetTickRate() {
  return Engine::network().tick_rate();
}

uint64_t Internals_Network_GetLocalSessionId() {
  return Engine::network().local_session_id();
}

uint32_t Internals_NetworkIdentity_GetNetId(Scene* scene,
                                            entt::entity entity) {
  return scene->GetComponent<NetworkIdentityComponent>(entity).net_id;
}

int Internals_NetworkIdentity_GetAuthority(Scene* scene,
                                           entt::entity entity) {
  return static_cast<int>(
      scene->GetComponent<NetworkIdentityComponent>(entity).authority);
}

uint64_t Internals_NetworkIdentity_GetOwnerSessionId(Scene* scene,
                                                     entt::entity entity) {
  return scene->GetComponent<NetworkIdentityComponent>(entity)
      .owner_session_id;
}

void Internals_NetworkIdentity_SetOwnerSessionId(Scene* scene,
                                                 entt::entity entity,
                                                 uint64_t session_id) {
  scene->GetComponent<NetworkIdentityComponent>(entity).owner_session_id =
      session_id;
}

void Internals_NetworkIdentity_SetAuthority(Scene* scene, entt::entity entity,
                                            int authority) {
  scene->GetComponent<NetworkIdentityComponent>(entity).authority =
      static_cast<NetworkAuthority>(authority);
}

void Internals_NetworkSceneManager_LoadScene(MonoString* scene, int mode) {
  Engine::network_scene_manager().LoadScene(ReadAssetHandle(scene),
                                            FromInt(mode));
}

void Internals_NetworkSceneManager_LoadSceneWithLoading(MonoString* target,
                                                        MonoString* loading) {
  Engine::network_scene_manager().LoadSceneWithLoading(
      ReadAssetHandle(target), ReadAssetHandle(loading));
}

#define GET_NET_IDENTITY_OR_RETURN(sp, eid, retval) \
  VALIDATE_SCENE_OR_RETURN(sp, eid, retval);        \
  if (!scene->HasComponent<NetworkIdentityComponent>(handle)) \
    return retval;                                  \
  auto& net_identity = scene->GetComponent<NetworkIdentityComponent>(handle)

// Serializes a MonoArray of object args to a JSON array buffer using the
// ScriptFieldTypeRegistry. The type of each arg is inferred from its class.
static std::shared_ptr<znet::Buffer> SerializeRpcArgs(MonoArray* args) {
  if (!args) return nullptr;
  uintptr_t len = mono_array_length(args);
  if (len == 0) return nullptr;

  nlohmann::json arr = nlohmann::json::array();
  for (uintptr_t i = 0; i < len; i++) {
    MonoObject* arg = mono_array_get(args, MonoObject*, i);
    if (!arg) {
      arr.push_back({{"type", ""}, {"value", nullptr}});
      continue;
    }
    std::string type_name =
        mono_type_get_name(mono_class_get_type(mono_object_get_class(arg)));
    nlohmann::json val_json;
    if (!ScriptFieldTypeRegistry::SerializeValue(type_name, arg, val_json)) {
      LOG_WARN("Unsupported RPC argument type: {}", type_name);
      val_json = nullptr;
    }
    arr.push_back({{"type", type_name}, {"value", val_json}});
  }

  std::string json_str = arr.dump();
  auto buf = std::make_shared<znet::Buffer>();
  buf->WriteString(json_str);
  return buf;
}

// Delivery policy comes from the [ServerRpc] attribute on the C# side, which
// is where a per-tick RPC gets to say it should not be retransmitted.
static NetworkSendOptions RpcOptions(int32_t channel, bool reliable,
                                     bool ordered) {
  NetworkSendOptions options;
  options.channel = static_cast<uint8_t>(channel);
  options.reliable = reliable;
  options.ordered = ordered;
  return options;
}

void Internals_Network_SendServerRpc(uint64_t scene_ptr, uint64_t entity_id,
                                     MonoString* rpc_name, MonoArray* args,
                                     int32_t channel, bool reliable,
                                     bool ordered) {
  GET_NET_IDENTITY_OR_RETURN(scene_ptr, entity_id, );
  char* name = mono_string_to_utf8(rpc_name);
  Engine::network().SendServerRpc(net_identity.net_id, name,
                                  SerializeRpcArgs(args),
                                  RpcOptions(channel, reliable, ordered));
  mono_free(name);
}

void Internals_Network_SendClientRpc(uint64_t scene_ptr, uint64_t entity_id,
                                     MonoString* rpc_name, MonoArray* args,
                                     int32_t channel, bool reliable,
                                     bool ordered) {
  GET_NET_IDENTITY_OR_RETURN(scene_ptr, entity_id, );
  char* name = mono_string_to_utf8(rpc_name);
  Engine::network().SendClientRpc(net_identity.net_id, name,
                                  SerializeRpcArgs(args),
                                  RpcOptions(channel, reliable, ordered));
  mono_free(name);
}

void Internals_Network_SetPredictionBlend(float v) {
  Engine::network().set_prediction_blend(v);
}

void Internals_Network_SetPredictionSnapDistance(float v) {
  Engine::network().set_prediction_snap_distance(v);
}

void Internals_Network_SetSyncVar(uint64_t scene_ptr, uint64_t entity_id,
                                  MonoString* name, MonoObject* value) {
  GET_NET_IDENTITY_OR_RETURN(scene_ptr, entity_id, );
  char* cname = mono_string_to_utf8(name);
  std::string key(cname);
  mono_free(cname);

  if (!value) {
    return;
  }

  MonoType* mono_type = mono_class_get_type(mono_object_get_class(value));
  int type_id = mono_type_get_type(mono_type);

  nlohmann::json j;
  switch (type_id) {
    case MONO_TYPE_I4:
      j = *(int*)mono_object_unbox(value);
      break;
    case MONO_TYPE_R4:
      j = *(float*)mono_object_unbox(value);
      break;
    case MONO_TYPE_BOOLEAN:
      j = *(bool*)mono_object_unbox(value);
      break;
    case MONO_TYPE_STRING: {
      char* str = mono_string_to_utf8((MonoString*)value);
      j = std::string(str);
      mono_free(str);
      break;
    }
    default:
      LOG_WARN("Unsupported sync var type for '{}'", key);
      return;
  }
  net_identity.sync_vars[key] = j;
}

MonoObject* Internals_Network_GetSyncVar(uint64_t scene_ptr,
                                         uint64_t entity_id,
                                         MonoString* name) {
  GET_NET_IDENTITY_OR_RETURN(scene_ptr, entity_id, nullptr);
  char* cname = mono_string_to_utf8(name);
  std::string key(cname);
  mono_free(cname);

  auto it = net_identity.sync_vars.find(key);
  if (it == net_identity.sync_vars.end()) {
    return nullptr;
  }

  MonoDomain* domain = mono_domain_get();
  const auto& val = it->second;

  if (val.is_number_integer()) {
    int v = val.get<int>();
    return mono_value_box(domain, mono_get_int32_class(), &v);
  }
  if (val.is_number_float()) {
    float v = val.get<float>();
    return mono_value_box(domain, mono_get_single_class(), &v);
  }
  if (val.is_boolean()) {
    bool v = val.get<bool>();
    MonoBoolean mb = v ? 1 : 0;
    return mono_value_box(domain, mono_get_boolean_class(), &mb);
  }
  if (val.is_string()) {
    return (MonoObject*)mono_string_new(domain,
                                        val.get<std::string>().c_str());
  }

  return nullptr;
}

// --- Cursor bindings ---

// There is no cursor without a window, as in a headless run.
void Internals_Cursor_SetState(MonoString* state) {
  if (!Engine::has_cursor_manager()) {
    return;
  }
  char* cstr = mono_string_to_utf8(state);
  Engine::cursor_manager().SetCursorState(cstr);
  mono_free(cstr);
}

MonoString* Internals_Cursor_GetState() {
  if (!Engine::has_cursor_manager()) {
    return mono_string_new(mono_domain_get(), "");
  }
  const auto& state = Engine::cursor_manager().GetCursorState();
  return mono_string_new(mono_domain_get(), state.c_str());
}

// -- Files --

// Null when there is no such file.
static MonoString* ReadTextFile(const std::string& vfs_path) {
  VirtualFileSystem& vfs = *Engine::vfs();
  if (!vfs.FileExists(vfs_path)) {
    return nullptr;
  }
  VfsFile file = vfs.Open(vfs_path);
  std::string content(reinterpret_cast<const char*>(file.Data()), file.Size());
  return mono_string_new(Engine::script_manager().app_domain(),
                         content.c_str());
}

// Seconds since the epoch, or 0 when there is no file on disk. An archive has
// none, so hot reload built on this switches itself off in a shipped build.
static int64_t ReadModifiedTime(const std::string& vfs_path) {
  std::optional<std::filesystem::path> physical =
      Engine::vfs()->GetPhysicalPath(vfs_path);
  if (!physical) {
    return 0;
  }
#ifdef __APPLE__
  // Its library has no way from the clock of files to the one of the system.
  struct stat status;
  return stat(physical->c_str(), &status) == 0 ? status.st_mtime : 0;
#else
  std::error_code ec;
  std::filesystem::file_time_type time =
      std::filesystem::last_write_time(*physical, ec);
  if (ec) {
    return 0;
  }
  // The clock of files counts from a time of its own.
  return std::chrono::duration_cast<std::chrono::seconds>(
             std::chrono::clock_cast<std::chrono::system_clock>(time)
                 .time_since_epoch())
      .count();
#endif
}

// The path of a file of the player. Empty, with an error, for anything else:
// what ships with the game is an asset and has a handle.
static std::string ReadUserPath(MonoString* path) {
  if (!path) {
    return "";
  }
  std::string vfs_path = ReadString(path);
  if (!VirtualFileSystem::IsUserPath(vfs_path)) {
    LOG_ERROR("Files only reaches user://, use a TextAsset for '{}'", vfs_path);
    return "";
  }
  return vfs_path;
}

MonoString* Internals_Files_ReadText(MonoString* path) {
  std::string vfs_path = ReadUserPath(path);
  return vfs_path.empty() ? nullptr : ReadTextFile(vfs_path);
}

bool Internals_Files_Exists(MonoString* path) {
  std::string vfs_path = ReadUserPath(path);
  return !vfs_path.empty() && Engine::vfs()->FileExists(vfs_path);
}

int64_t Internals_Files_GetModifiedTime(MonoString* path) {
  std::string vfs_path = ReadUserPath(path);
  return vfs_path.empty() ? 0 : ReadModifiedTime(vfs_path);
}

// The file of a text asset, empty when `asset` is not one.
static std::string FindTextFile(MonoString* asset) {
  const AssetMetadata* meta =
      Engine::asset_manager().GetMetadata(ReadAssetHandle(asset));
  return meta && meta->type == AssetType::Text ? meta->virtual_source_path : "";
}

MonoString* Internals_TextAsset_ReadText(MonoString* asset) {
  std::string vfs_path = FindTextFile(asset);
  return vfs_path.empty() ? nullptr : ReadTextFile(vfs_path);
}

int64_t Internals_TextAsset_GetModifiedTime(MonoString* asset) {
  std::string vfs_path = FindTextFile(asset);
  return vfs_path.empty() ? 0 : ReadModifiedTime(vfs_path);
}

bool Internals_Files_WriteText(MonoString* path, MonoString* text) {
  return path && text &&
         Engine::vfs()->WriteUserFile(ReadString(path), ReadString(text));
}

MonoArray* Internals_Files_ReadBytes(MonoString* path) {
  const std::string vfs_path = ReadUserPath(path);
  if (vfs_path.empty() || !Engine::vfs()->FileExists(vfs_path)) {
    return nullptr;
  }
  VfsFile file = Engine::vfs()->Open(vfs_path);
  MonoArray* bytes = mono_array_new(Engine::script_manager().app_domain(),
                                    mono_get_byte_class(), file.Size());
  if (file.Size() > 0) {
    std::memcpy(mono_array_addr(bytes, uint8_t, 0), file.Data(), file.Size());
  }
  return bytes;
}

bool Internals_Files_WriteBytes(MonoString* path, MonoArray* bytes) {
  const std::string vfs_path = bytes ? ReadUserPath(path) : "";
  if (vfs_path.empty()) {
    return false;
  }
  const size_t size = mono_array_length(bytes);
  std::string content;
  if (size > 0) {
    content.assign(mono_array_addr(bytes, char, 0), size);
  }
  return Engine::vfs()->WriteUserFile(vfs_path, content);
}

bool Internals_Files_ShowFolder(MonoString* folder) {
  // A run without a window has nobody to show it to.
  if (Engine::properties().headless) {
    return false;
  }
  const std::optional<std::filesystem::path> path =
      Engine::vfs()->MakeUserFolder(ReadString(folder));
  return path && dialogs::ShowFolder(*path);
}

MonoArray* Internals_Files_List(MonoString* folder) {
  const std::vector<std::string> files =
      Engine::vfs()->ListUserFiles(ReadString(folder));
  MonoDomain* domain = Engine::script_manager().app_domain();
  MonoArray* names =
      mono_array_new(domain, mono_get_string_class(), files.size());
  for (size_t i = 0; i < files.size(); i++) {
    mono_array_setref(names, i, mono_string_new(domain, files[i].c_str()));
  }
  return names;
}

bool Internals_Files_Delete(MonoString* path) {
  return path && Engine::vfs()->DeleteUserFile(ReadString(path));
}

void RegisterScriptGlue() {
  PROFILE_ZONE_SCOPED_N("RegisterScriptGlue");
  WIESEL_ADD_INTERNAL_CALL(Input_GetAxis);
  WIESEL_ADD_INTERNAL_CALL(Input_GetKey);
  WIESEL_ADD_INTERNAL_CALL(Input_GetKeyDown);
  WIESEL_ADD_INTERNAL_CALL(Input_GetKeyUp);
  WIESEL_ADD_INTERNAL_CALL(Input_IsKeyHeld);
  WIESEL_ADD_INTERNAL_CALL(Input_GetKeyName);
  WIESEL_ADD_INTERNAL_CALL(Input_GetClipboard);
  WIESEL_ADD_INTERNAL_CALL(Input_SetClipboard);
  WIESEL_ADD_INTERNAL_CALL(Input_SetCursorMode);
  WIESEL_ADD_INTERNAL_CALL(Input_GetCursorMode);
  WIESEL_ADD_INTERNAL_CALL(Behavior_GetComponent);
  WIESEL_ADD_INTERNAL_CALL(Behavior_HasComponent);
  WIESEL_ADD_INTERNAL_CALL(TransformComponent_GetPositionX);
  WIESEL_ADD_INTERNAL_CALL(TransformComponent_GetPositionY);
  WIESEL_ADD_INTERNAL_CALL(TransformComponent_GetPositionZ);
  WIESEL_ADD_INTERNAL_CALL(TransformComponent_SetPositionX);
  WIESEL_ADD_INTERNAL_CALL(TransformComponent_SetPositionY);
  WIESEL_ADD_INTERNAL_CALL(TransformComponent_SetPositionZ);
  WIESEL_ADD_INTERNAL_CALL(TransformComponent_GetRotationX);
  WIESEL_ADD_INTERNAL_CALL(TransformComponent_GetRotationY);
  WIESEL_ADD_INTERNAL_CALL(TransformComponent_GetRotationZ);
  WIESEL_ADD_INTERNAL_CALL(TransformComponent_SetRotationX);
  WIESEL_ADD_INTERNAL_CALL(TransformComponent_SetRotationY);
  WIESEL_ADD_INTERNAL_CALL(TransformComponent_SetRotationZ);
  WIESEL_ADD_INTERNAL_CALL(TransformComponent_GetScaleX);
  WIESEL_ADD_INTERNAL_CALL(TransformComponent_GetScaleY);
  WIESEL_ADD_INTERNAL_CALL(TransformComponent_GetScaleZ);
  WIESEL_ADD_INTERNAL_CALL(TransformComponent_SetScaleX);
  WIESEL_ADD_INTERNAL_CALL(TransformComponent_SetScaleY);
  WIESEL_ADD_INTERNAL_CALL(TransformComponent_SetScaleZ);
  WIESEL_ADD_INTERNAL_CALL(TransformComponent_SetPosition);
  WIESEL_ADD_INTERNAL_CALL(TransformComponent_SetRotation);
  WIESEL_ADD_INTERNAL_CALL(TransformComponent_SetScale);
  WIESEL_ADD_INTERNAL_CALL(TransformComponent_GetForward);
  WIESEL_ADD_INTERNAL_CALL(TransformComponent_GetBackward);
  WIESEL_ADD_INTERNAL_CALL(TransformComponent_GetLeft);
  WIESEL_ADD_INTERNAL_CALL(TransformComponent_GetRight);
  WIESEL_ADD_INTERNAL_CALL(TransformComponent_GetUp);
  WIESEL_ADD_INTERNAL_CALL(TransformComponent_GetDown);
  WIESEL_ADD_INTERNAL_CALL(TransformComponent_GetWorldPosition);
  WIESEL_ADD_INTERNAL_CALL(TransformComponent_GetWorldScale);
  WIESEL_ADD_INTERNAL_CALL(TransformComponent_LocalToWorldDirection);
  WIESEL_ADD_INTERNAL_CALL(TransformComponent_WorldToLocalDirection);
  WIESEL_ADD_INTERNAL_CALL(TransformComponent_LocalToWorldPoint);
  WIESEL_ADD_INTERNAL_CALL(TransformComponent_WorldToLocalPoint);
  WIESEL_ADD_INTERNAL_CALL(TransformComponent_Translate);
  WIESEL_ADD_INTERNAL_CALL(TransformComponent_Rotate);
  // BoxColliderComponent
  WIESEL_ADD_INTERNAL_CALL(BoxCollider_GetOffsetX);
  WIESEL_ADD_INTERNAL_CALL(BoxCollider_GetOffsetY);
  WIESEL_ADD_INTERNAL_CALL(BoxCollider_GetOffsetZ);
  WIESEL_ADD_INTERNAL_CALL(BoxCollider_SetOffsetX);
  WIESEL_ADD_INTERNAL_CALL(BoxCollider_SetOffsetY);
  WIESEL_ADD_INTERNAL_CALL(BoxCollider_SetOffsetZ);
  WIESEL_ADD_INTERNAL_CALL(BoxCollider_GetHalfExtentsX);
  WIESEL_ADD_INTERNAL_CALL(BoxCollider_GetHalfExtentsY);
  WIESEL_ADD_INTERNAL_CALL(BoxCollider_GetHalfExtentsZ);
  WIESEL_ADD_INTERNAL_CALL(BoxCollider_SetHalfExtentsX);
  WIESEL_ADD_INTERNAL_CALL(BoxCollider_SetHalfExtentsY);
  WIESEL_ADD_INTERNAL_CALL(BoxCollider_SetHalfExtentsZ);
  WIESEL_ADD_INTERNAL_CALL(BoxCollider_GetIsTrigger);
  WIESEL_ADD_INTERNAL_CALL(BoxCollider_SetIsTrigger);
  // SphereColliderComponent
  WIESEL_ADD_INTERNAL_CALL(SphereCollider_GetOffsetX);
  WIESEL_ADD_INTERNAL_CALL(SphereCollider_GetOffsetY);
  WIESEL_ADD_INTERNAL_CALL(SphereCollider_GetOffsetZ);
  WIESEL_ADD_INTERNAL_CALL(SphereCollider_SetOffsetX);
  WIESEL_ADD_INTERNAL_CALL(SphereCollider_SetOffsetY);
  WIESEL_ADD_INTERNAL_CALL(SphereCollider_SetOffsetZ);
  WIESEL_ADD_INTERNAL_CALL(SphereCollider_GetRadius);
  WIESEL_ADD_INTERNAL_CALL(SphereCollider_SetRadius);
  WIESEL_ADD_INTERNAL_CALL(SphereCollider_GetIsTrigger);
  WIESEL_ADD_INTERNAL_CALL(SphereCollider_SetIsTrigger);

  // CapsuleColliderComponent
  WIESEL_ADD_INTERNAL_CALL(CapsuleCollider_GetOffsetX);
  WIESEL_ADD_INTERNAL_CALL(CapsuleCollider_GetOffsetY);
  WIESEL_ADD_INTERNAL_CALL(CapsuleCollider_GetOffsetZ);
  WIESEL_ADD_INTERNAL_CALL(CapsuleCollider_SetOffsetX);
  WIESEL_ADD_INTERNAL_CALL(CapsuleCollider_SetOffsetY);
  WIESEL_ADD_INTERNAL_CALL(CapsuleCollider_SetOffsetZ);
  WIESEL_ADD_INTERNAL_CALL(CapsuleCollider_GetRadius);
  WIESEL_ADD_INTERNAL_CALL(CapsuleCollider_SetRadius);
  WIESEL_ADD_INTERNAL_CALL(CapsuleCollider_GetHeight);
  WIESEL_ADD_INTERNAL_CALL(CapsuleCollider_SetHeight);
  WIESEL_ADD_INTERNAL_CALL(CapsuleCollider_GetAxis);
  WIESEL_ADD_INTERNAL_CALL(CapsuleCollider_SetAxis);
  WIESEL_ADD_INTERNAL_CALL(CapsuleCollider_GetIsTrigger);
  WIESEL_ADD_INTERNAL_CALL(CapsuleCollider_SetIsTrigger);
  // CharacterControllerComponent
  WIESEL_ADD_INTERNAL_CALL(CharacterController_Move);
  WIESEL_ADD_INTERNAL_CALL(CharacterController_Jump);
  WIESEL_ADD_INTERNAL_CALL(CharacterController_GetIsGrounded);
  WIESEL_ADD_INTERNAL_CALL(CharacterController_GetGroundEntity);
  WIESEL_ADD_INTERNAL_CALL(CharacterController_GetGroundNormalX);
  WIESEL_ADD_INTERNAL_CALL(CharacterController_GetGroundNormalY);
  WIESEL_ADD_INTERNAL_CALL(CharacterController_GetGroundNormalZ);
  WIESEL_ADD_INTERNAL_CALL(CharacterController_GetMaxSpeed);
  WIESEL_ADD_INTERNAL_CALL(CharacterController_SetMaxSpeed);
  WIESEL_ADD_INTERNAL_CALL(CharacterController_GetAcceleration);
  WIESEL_ADD_INTERNAL_CALL(CharacterController_SetAcceleration);
  WIESEL_ADD_INTERNAL_CALL(CharacterController_GetAirAcceleration);
  WIESEL_ADD_INTERNAL_CALL(CharacterController_SetAirAcceleration);
  WIESEL_ADD_INTERNAL_CALL(CharacterController_GetJumpSpeed);
  WIESEL_ADD_INTERNAL_CALL(CharacterController_SetJumpSpeed);
  WIESEL_ADD_INTERNAL_CALL(CharacterController_GetUprightStiffness);
  WIESEL_ADD_INTERNAL_CALL(CharacterController_SetUprightStiffness);
  WIESEL_ADD_INTERNAL_CALL(CharacterController_GetUprightDamping);
  WIESEL_ADD_INTERNAL_CALL(CharacterController_SetUprightDamping);
  WIESEL_ADD_INTERNAL_CALL(CharacterController_GetGroundCheckDistance);
  WIESEL_ADD_INTERNAL_CALL(CharacterController_SetGroundCheckDistance);
  WIESEL_ADD_INTERNAL_CALL(CharacterController_GetMaxSlopeDegrees);
  WIESEL_ADD_INTERNAL_CALL(CharacterController_SetMaxSlopeDegrees);
  WIESEL_ADD_INTERNAL_CALL(CharacterController_GetInheritPlatformVelocity);
  WIESEL_ADD_INTERNAL_CALL(CharacterController_SetInheritPlatformVelocity);

  // ConstraintComponent
  WIESEL_ADD_INTERNAL_CALL(Constraint_GetType);
  WIESEL_ADD_INTERNAL_CALL(Constraint_SetType);
  WIESEL_ADD_INTERNAL_CALL(Constraint_GetTarget);
  WIESEL_ADD_INTERNAL_CALL(Constraint_SetTarget);
  WIESEL_ADD_INTERNAL_CALL(Constraint_SetAnchorA);
  WIESEL_ADD_INTERNAL_CALL(Constraint_GetAnchorAX);
  WIESEL_ADD_INTERNAL_CALL(Constraint_GetAnchorAY);
  WIESEL_ADD_INTERNAL_CALL(Constraint_GetAnchorAZ);
  WIESEL_ADD_INTERNAL_CALL(Constraint_SetAnchorB);
  WIESEL_ADD_INTERNAL_CALL(Constraint_GetAnchorBX);
  WIESEL_ADD_INTERNAL_CALL(Constraint_GetAnchorBY);
  WIESEL_ADD_INTERNAL_CALL(Constraint_GetAnchorBZ);
  WIESEL_ADD_INTERNAL_CALL(Constraint_SetAxis);
  WIESEL_ADD_INTERNAL_CALL(Constraint_GetAxisX);
  WIESEL_ADD_INTERNAL_CALL(Constraint_GetAxisY);
  WIESEL_ADD_INTERNAL_CALL(Constraint_GetAxisZ);
  WIESEL_ADD_INTERNAL_CALL(Constraint_GetMinDistance);
  WIESEL_ADD_INTERNAL_CALL(Constraint_SetMinDistance);
  WIESEL_ADD_INTERNAL_CALL(Constraint_GetMaxDistance);
  WIESEL_ADD_INTERNAL_CALL(Constraint_SetMaxDistance);
  WIESEL_ADD_INTERNAL_CALL(Constraint_GetLimitMin);
  WIESEL_ADD_INTERNAL_CALL(Constraint_SetLimitMin);
  WIESEL_ADD_INTERNAL_CALL(Constraint_GetLimitMax);
  WIESEL_ADD_INTERNAL_CALL(Constraint_SetLimitMax);
  WIESEL_ADD_INTERNAL_CALL(Constraint_GetSpringFrequency);
  WIESEL_ADD_INTERNAL_CALL(Constraint_SetSpringFrequency);
  WIESEL_ADD_INTERNAL_CALL(Constraint_GetSpringDamping);
  WIESEL_ADD_INTERNAL_CALL(Constraint_SetSpringDamping);
  WIESEL_ADD_INTERNAL_CALL(Constraint_GetBreakForce);
  WIESEL_ADD_INTERNAL_CALL(Constraint_SetBreakForce);
  WIESEL_ADD_INTERNAL_CALL(Constraint_GetEnabled);
  WIESEL_ADD_INTERNAL_CALL(Constraint_SetEnabled);
  WIESEL_ADD_INTERNAL_CALL(Constraint_GetIsBroken);
  WIESEL_ADD_INTERNAL_CALL(Constraint_Reset);

  // RigidBodyComponent
  WIESEL_ADD_INTERNAL_CALL(RigidBody_GetType);
  WIESEL_ADD_INTERNAL_CALL(RigidBody_SetType);
  WIESEL_ADD_INTERNAL_CALL(RigidBody_GetMass);
  WIESEL_ADD_INTERNAL_CALL(RigidBody_SetMass);
  WIESEL_ADD_INTERNAL_CALL(RigidBody_GetLinearVelocityX);
  WIESEL_ADD_INTERNAL_CALL(RigidBody_GetLinearVelocityY);
  WIESEL_ADD_INTERNAL_CALL(RigidBody_GetLinearVelocityZ);
  WIESEL_ADD_INTERNAL_CALL(RigidBody_SetLinearVelocity);
  WIESEL_ADD_INTERNAL_CALL(RigidBody_GetAngularVelocityX);
  WIESEL_ADD_INTERNAL_CALL(RigidBody_GetAngularVelocityY);
  WIESEL_ADD_INTERNAL_CALL(RigidBody_GetAngularVelocityZ);
  WIESEL_ADD_INTERNAL_CALL(RigidBody_SetAngularVelocity);
  WIESEL_ADD_INTERNAL_CALL(RigidBody_GetFriction);
  WIESEL_ADD_INTERNAL_CALL(RigidBody_SetFriction);
  WIESEL_ADD_INTERNAL_CALL(RigidBody_GetRestitution);
  WIESEL_ADD_INTERNAL_CALL(RigidBody_SetRestitution);
  WIESEL_ADD_INTERNAL_CALL(RigidBody_GetLinearDamping);
  WIESEL_ADD_INTERNAL_CALL(RigidBody_SetLinearDamping);
  WIESEL_ADD_INTERNAL_CALL(RigidBody_GetAngularDamping);
  WIESEL_ADD_INTERNAL_CALL(RigidBody_SetAngularDamping);
  WIESEL_ADD_INTERNAL_CALL(RigidBody_AddForce);
  WIESEL_ADD_INTERNAL_CALL(RigidBody_AddImpulse);
  WIESEL_ADD_INTERNAL_CALL(RigidBody_AddForceAtPosition);
  WIESEL_ADD_INTERNAL_CALL(RigidBody_AddImpulseAtPosition);
  WIESEL_ADD_INTERNAL_CALL(RigidBody_AddTorque);
  WIESEL_ADD_INTERNAL_CALL(RigidBody_GetMotionQuality);
  WIESEL_ADD_INTERNAL_CALL(RigidBody_SetMotionQuality);
  // Physics queries
  WIESEL_ADD_INTERNAL_CALL(Physics_Raycast);
  WIESEL_ADD_INTERNAL_CALL(Physics_OverlapBox);
  WIESEL_ADD_INTERNAL_CALL(Physics_OverlapSphere);
  WIESEL_ADD_INTERNAL_CALL(Physics_GetFixedTimeStep);
  WIESEL_ADD_INTERNAL_CALL(Physics_SetFixedTimeStep);
  WIESEL_ADD_INTERNAL_CALL(Physics_GetMaxStepsPerFrame);
  WIESEL_ADD_INTERNAL_CALL(Physics_SetMaxStepsPerFrame);
  WIESEL_ADD_INTERNAL_CALL(Physics_SetSolverIterations);
  WIESEL_ADD_INTERNAL_CALL(Physics_GetVelocitySteps);
  WIESEL_ADD_INTERNAL_CALL(Physics_GetPositionSteps);
  // RectangleTransformComponent
  WIESEL_ADD_INTERNAL_CALL(RectTransform_GetPositionX);
  WIESEL_ADD_INTERNAL_CALL(RectTransform_GetPositionY);
  WIESEL_ADD_INTERNAL_CALL(RectTransform_SetPositionX);
  WIESEL_ADD_INTERNAL_CALL(RectTransform_SetPositionY);
  WIESEL_ADD_INTERNAL_CALL(RectTransform_GetRotation);
  WIESEL_ADD_INTERNAL_CALL(RectTransform_SetRotation);
  WIESEL_ADD_INTERNAL_CALL(RectTransform_GetSizeX);
  WIESEL_ADD_INTERNAL_CALL(RectTransform_GetSizeY);
  WIESEL_ADD_INTERNAL_CALL(RectTransform_SetSizeX);
  WIESEL_ADD_INTERNAL_CALL(RectTransform_SetSizeY);
  WIESEL_ADD_INTERNAL_CALL(RectTransform_GetScaleX);
  WIESEL_ADD_INTERNAL_CALL(RectTransform_GetScaleY);
  WIESEL_ADD_INTERNAL_CALL(RectTransform_SetScaleX);
  WIESEL_ADD_INTERNAL_CALL(RectTransform_SetScaleY);
  WIESEL_ADD_INTERNAL_CALL(RectTransform_GetAnchor);
  WIESEL_ADD_INTERNAL_CALL(RectTransform_SetAnchor);
  WIESEL_ADD_INTERNAL_CALL(RectTransform_GetPivot);
  WIESEL_ADD_INTERNAL_CALL(RectTransform_SetPivot);
  WIESEL_ADD_INTERNAL_CALL(RectTransform_GetSizeModeX);
  WIESEL_ADD_INTERNAL_CALL(RectTransform_SetSizeModeX);
  WIESEL_ADD_INTERNAL_CALL(RectTransform_GetSizeModeY);
  WIESEL_ADD_INTERNAL_CALL(RectTransform_SetSizeModeY);
  WIESEL_ADD_INTERNAL_CALL(RectTransform_GetPaddingLeft);
  WIESEL_ADD_INTERNAL_CALL(RectTransform_GetPaddingTop);
  WIESEL_ADD_INTERNAL_CALL(RectTransform_GetPaddingRight);
  WIESEL_ADD_INTERNAL_CALL(RectTransform_GetPaddingBottom);
  WIESEL_ADD_INTERNAL_CALL(RectTransform_SetPaddingLeft);
  WIESEL_ADD_INTERNAL_CALL(RectTransform_SetPaddingTop);
  WIESEL_ADD_INTERNAL_CALL(RectTransform_SetPaddingRight);
  WIESEL_ADD_INTERNAL_CALL(RectTransform_SetPaddingBottom);
  WIESEL_ADD_INTERNAL_CALL(RectTransform_GetComputedPositionX);
  WIESEL_ADD_INTERNAL_CALL(RectTransform_GetComputedPositionY);
  WIESEL_ADD_INTERNAL_CALL(RectTransform_GetComputedSizeX);
  WIESEL_ADD_INTERNAL_CALL(RectTransform_GetComputedSizeY);
  // CanvasComponent
  WIESEL_ADD_INTERNAL_CALL(Canvas_GetDirection);
  WIESEL_ADD_INTERNAL_CALL(Canvas_SetDirection);
  WIESEL_ADD_INTERNAL_CALL(Canvas_GetAlignment);
  WIESEL_ADD_INTERNAL_CALL(Canvas_SetAlignment);
  WIESEL_ADD_INTERNAL_CALL(Canvas_GetSpacing);
  WIESEL_ADD_INTERNAL_CALL(Canvas_SetSpacing);
  WIESEL_ADD_INTERNAL_CALL(Canvas_GetSortOrder);
  WIESEL_ADD_INTERNAL_CALL(Canvas_SetSortOrder);
  WIESEL_ADD_INTERNAL_CALL(Animator_SetBool);
  WIESEL_ADD_INTERNAL_CALL(Animator_SetInt);
  WIESEL_ADD_INTERNAL_CALL(Animator_SetFloat);
  WIESEL_ADD_INTERNAL_CALL(Animator_SetTrigger);
  WIESEL_ADD_INTERNAL_CALL(Animator_GetBoneIndex);
  WIESEL_ADD_INTERNAL_CALL(Animator_SetBoneRotation);
  WIESEL_ADD_INTERNAL_CALL(Animator_SetBoneRotations);
  WIESEL_ADD_INTERNAL_CALL(Animator_ClearBoneRotation);
  WIESEL_ADD_INTERNAL_CALL(Animator_GetBool);
  WIESEL_ADD_INTERNAL_CALL(Animator_GetInt);
  WIESEL_ADD_INTERNAL_CALL(Animator_GetFloat);
  WIESEL_ADD_INTERNAL_CALL(Animator_Play);
  WIESEL_ADD_INTERNAL_CALL(Animator_GetState);
  WIESEL_ADD_INTERNAL_CALL(Animator_GetStateTime);
  WIESEL_ADD_INTERNAL_CALL(Animator_GetSpeed);
  WIESEL_ADD_INTERNAL_CALL(Animator_SetSpeed);
  WIESEL_ADD_INTERNAL_CALL(Animator_SetReachTarget);
  WIESEL_ADD_INTERNAL_CALL(Animator_ClearReachTarget);
  WIESEL_ADD_INTERNAL_CALL(BoneAttachment_GetBone);
  WIESEL_ADD_INTERNAL_CALL(BoneAttachment_SetBone);
  WIESEL_ADD_INTERNAL_CALL(Animator_GetIsPlaying);
  WIESEL_ADD_INTERNAL_CALL(Animator_SetIsPlaying);
  // SceneManager
  WIESEL_ADD_INTERNAL_CALL(SceneManager_LoadScene);
  WIESEL_ADD_INTERNAL_CALL(SceneManager_LoadSceneAsync);
  WIESEL_ADD_INTERNAL_CALL(SceneManager_LoadSceneWithLoading);
  WIESEL_ADD_INTERNAL_CALL(SceneManager_GetLoadProgress);
  WIESEL_ADD_INTERNAL_CALL(SceneManager_GetPendingAssetLoads);
  WIESEL_ADD_INTERNAL_CALL(SceneManager_IsSceneReady);
  WIESEL_ADD_INTERNAL_CALL(SceneManager_ActivateLoadedScene);
  WIESEL_ADD_INTERNAL_CALL(SceneManager_UnloadScene);
  WIESEL_ADD_INTERNAL_CALL(SceneManager_GetLoadedSceneCount);
  WIESEL_ADD_INTERNAL_CALL(SceneManager_GetLoadedScene);
  WIESEL_ADD_INTERNAL_CALL(SceneManager_FindScene);
  WIESEL_ADD_INTERNAL_CALL(SceneManager_MoveEntityToScene);
  WIESEL_ADD_INTERNAL_CALL(Scene_GetName);
  WIESEL_ADD_INTERNAL_CALL(Prefab_Instantiate);
  // Scene
  WIESEL_ADD_INTERNAL_CALL(Time_GetDeltaTime);
  WIESEL_ADD_INTERNAL_CALL(Time_GetTimeScale);
  WIESEL_ADD_INTERNAL_CALL(Time_SetTimeScale);
  WIESEL_ADD_INTERNAL_CALL(Time_GetElapsedTime);
  WIESEL_ADD_INTERNAL_CALL(Scene_CreateEntity);
  WIESEL_ADD_INTERNAL_CALL(Scene_FindEntity);
  WIESEL_ADD_INTERNAL_CALL(Scene_DestroyEntity);
  WIESEL_ADD_INTERNAL_CALL(Scene_GetSkybox);
  WIESEL_ADD_INTERNAL_CALL(Scene_SetSkybox);
  // Console
  WIESEL_ADD_INTERNAL_CALL(LightDirect_GetColorR);
  WIESEL_ADD_INTERNAL_CALL(LightDirect_GetColorG);
  WIESEL_ADD_INTERNAL_CALL(LightDirect_GetColorB);
  WIESEL_ADD_INTERNAL_CALL(LightDirect_SetColorR);
  WIESEL_ADD_INTERNAL_CALL(LightDirect_SetColorG);
  WIESEL_ADD_INTERNAL_CALL(LightDirect_SetColorB);
  WIESEL_ADD_INTERNAL_CALL(LightDirect_GetAmbient);
  WIESEL_ADD_INTERNAL_CALL(LightDirect_SetAmbient);
  WIESEL_ADD_INTERNAL_CALL(LightDirect_GetDiffuse);
  WIESEL_ADD_INTERNAL_CALL(LightDirect_SetDiffuse);
  WIESEL_ADD_INTERNAL_CALL(LightDirect_GetSpecular);
  WIESEL_ADD_INTERNAL_CALL(LightDirect_SetSpecular);
  WIESEL_ADD_INTERNAL_CALL(LightDirect_GetDensity);
  WIESEL_ADD_INTERNAL_CALL(LightDirect_SetDensity);
  WIESEL_ADD_INTERNAL_CALL(LightDirect_GetShadowSoftness);
  WIESEL_ADD_INTERNAL_CALL(LightDirect_SetShadowSoftness);
  WIESEL_ADD_INTERNAL_CALL(LightDirect_GetCastShadows);
  WIESEL_ADD_INTERNAL_CALL(LightDirect_SetCastShadows);

  WIESEL_ADD_INTERNAL_CALL(LightPoint_GetColorR);
  WIESEL_ADD_INTERNAL_CALL(LightPoint_GetColorG);
  WIESEL_ADD_INTERNAL_CALL(LightPoint_GetColorB);
  WIESEL_ADD_INTERNAL_CALL(LightPoint_SetColorR);
  WIESEL_ADD_INTERNAL_CALL(LightPoint_SetColorG);
  WIESEL_ADD_INTERNAL_CALL(LightPoint_SetColorB);
  WIESEL_ADD_INTERNAL_CALL(LightPoint_GetAmbient);
  WIESEL_ADD_INTERNAL_CALL(LightPoint_SetAmbient);
  WIESEL_ADD_INTERNAL_CALL(LightPoint_GetDiffuse);
  WIESEL_ADD_INTERNAL_CALL(LightPoint_SetDiffuse);
  WIESEL_ADD_INTERNAL_CALL(LightPoint_GetSpecular);
  WIESEL_ADD_INTERNAL_CALL(LightPoint_SetSpecular);
  WIESEL_ADD_INTERNAL_CALL(LightPoint_GetDensity);
  WIESEL_ADD_INTERNAL_CALL(LightPoint_SetDensity);
  WIESEL_ADD_INTERNAL_CALL(LightPoint_GetConstant);
  WIESEL_ADD_INTERNAL_CALL(LightPoint_SetConstant);
  WIESEL_ADD_INTERNAL_CALL(LightPoint_GetLinear);
  WIESEL_ADD_INTERNAL_CALL(LightPoint_SetLinear);
  WIESEL_ADD_INTERNAL_CALL(LightPoint_GetExp);
  WIESEL_ADD_INTERNAL_CALL(LightPoint_SetExp);
  WIESEL_ADD_INTERNAL_CALL(LightPoint_GetRange);
  WIESEL_ADD_INTERNAL_CALL(LightPoint_SetRange);
  WIESEL_ADD_INTERNAL_CALL(LightPoint_GetCastShadows);
  WIESEL_ADD_INTERNAL_CALL(LightPoint_SetCastShadows);

  WIESEL_ADD_INTERNAL_CALL(Entity_AddComponent);
  WIESEL_ADD_INTERNAL_CALL(Entity_RemoveComponent);

  WIESEL_ADD_INTERNAL_CALL(Input_GetMouseX);
  WIESEL_ADD_INTERNAL_CALL(Input_GetMouseY);
  WIESEL_ADD_INTERNAL_CALL(Input_GetMouseButton);
  WIESEL_ADD_INTERNAL_CALL(Input_GetMouseButtonDown);
  WIESEL_ADD_INTERNAL_CALL(Input_GetMouseButtonUp);
  WIESEL_ADD_INTERNAL_CALL(Input_GetTouchCount);
  WIESEL_ADD_INTERNAL_CALL(Input_GetTouch);
  WIESEL_ADD_INTERNAL_CALL(Input_HasTouchscreen);
  WIESEL_ADD_INTERNAL_CALL(Input_ShowKeyboard);
  WIESEL_ADD_INTERNAL_CALL(Screen_GetSafeInsets);
  WIESEL_ADD_INTERNAL_CALL(Input_GetGamepadButton);
  WIESEL_ADD_INTERNAL_CALL(Input_GetGamepadAxis);
  WIESEL_ADD_INTERNAL_CALL(Input_GetConnectedGamepadCount);
  WIESEL_ADD_INTERNAL_CALL(Input_IsGamepadConnected);
  WIESEL_ADD_INTERNAL_CALL(Input_GetGamepadName);
  WIESEL_ADD_INTERNAL_CALL(Input_Rumble);
  WIESEL_ADD_INTERNAL_CALL(Input_CanVibrate);
  WIESEL_ADD_INTERNAL_CALL(Input_Vibrate);
  WIESEL_ADD_INTERNAL_CALL(Application_GetGameCommit);
  WIESEL_ADD_INTERNAL_CALL(Application_GetCompatibility);
  WIESEL_ADD_INTERNAL_CALL(Application_GetEngineCommit);
  WIESEL_ADD_INTERNAL_CALL(Discord_Show);
  WIESEL_ADD_INTERNAL_CALL(Discord_Clear);
  WIESEL_ADD_INTERNAL_CALL(DeveloperTools_GetConsoleAllowed);
  WIESEL_ADD_INTERNAL_CALL(DeveloperTools_SetConsoleAllowed);
  WIESEL_ADD_INTERNAL_CALL(DeveloperTools_GetProfilerAllowed);
  WIESEL_ADD_INTERNAL_CALL(DeveloperTools_SetProfilerAllowed);
  WIESEL_ADD_INTERNAL_CALL(Profiler_Begin);
  WIESEL_ADD_INTERNAL_CALL(Profiler_End);

  WIESEL_ADD_INTERNAL_CALL(Entity_HasTag);
  WIESEL_ADD_INTERNAL_CALL(Entity_AddTag);
  WIESEL_ADD_INTERNAL_CALL(Entity_RemoveTag);
  WIESEL_ADD_INTERNAL_CALL(TagComponent_GetName);
  WIESEL_ADD_INTERNAL_CALL(TagComponent_SetName);
  WIESEL_ADD_INTERNAL_CALL(Scene_FindEntitiesByTag);
  WIESEL_ADD_INTERNAL_CALL(Entity_IsValid);
  WIESEL_ADD_INTERNAL_CALL(Entity_GetChildCount);
  WIESEL_ADD_INTERNAL_CALL(Entity_GetChild);
  WIESEL_ADD_INTERNAL_CALL(Entity_SetParent);

  WIESEL_ADD_INTERNAL_CALL(Camera_GetProjectionMode);
  WIESEL_ADD_INTERNAL_CALL(Camera_SetProjectionMode);
  WIESEL_ADD_INTERNAL_CALL(Camera_GetFOV);
  WIESEL_ADD_INTERNAL_CALL(Camera_SetFOV);
  WIESEL_ADD_INTERNAL_CALL(Camera_GetOrthoSize);
  WIESEL_ADD_INTERNAL_CALL(Camera_SetOrthoSize);
  WIESEL_ADD_INTERNAL_CALL(Camera_GetNearPlane);
  WIESEL_ADD_INTERNAL_CALL(Camera_SetNearPlane);
  WIESEL_ADD_INTERNAL_CALL(Camera_GetFarPlane);
  WIESEL_ADD_INTERNAL_CALL(Camera_SetFarPlane);
  WIESEL_ADD_INTERNAL_CALL(Camera_ViewPointToRay);
  WIESEL_ADD_INTERNAL_CALL(Camera_ScreenPointToRay);
  WIESEL_ADD_INTERNAL_CALL(Camera_WorldToScreenPoint);
  WIESEL_ADD_INTERNAL_CALL(Camera_GetEnabled);
  WIESEL_ADD_INTERNAL_CALL(Camera_SetEnabled);
  WIESEL_ADD_INTERNAL_CALL(Camera_GetView);
  WIESEL_ADD_INTERNAL_CALL(Camera_SetView);
  WIESEL_ADD_INTERNAL_CALL(Camera_GetBgColorR);
  WIESEL_ADD_INTERNAL_CALL(Camera_GetBgColorG);
  WIESEL_ADD_INTERNAL_CALL(Camera_GetBgColorB);
  WIESEL_ADD_INTERNAL_CALL(Camera_GetBgColorA);
  WIESEL_ADD_INTERNAL_CALL(Camera_SetBgColorR);
  WIESEL_ADD_INTERNAL_CALL(Camera_SetBgColorG);
  WIESEL_ADD_INTERNAL_CALL(Camera_SetBgColorB);
  WIESEL_ADD_INTERNAL_CALL(Camera_SetBgColorA);

  // SpriteRenderer
  WIESEL_ADD_INTERNAL_CALL(SpriteRenderer_GetFlipX);
  WIESEL_ADD_INTERNAL_CALL(SpriteRenderer_SetFlipX);
  WIESEL_ADD_INTERNAL_CALL(SpriteRenderer_GetFlipY);
  WIESEL_ADD_INTERNAL_CALL(SpriteRenderer_SetFlipY);
  WIESEL_ADD_INTERNAL_CALL(SpriteRenderer_GetTintR);
  WIESEL_ADD_INTERNAL_CALL(SpriteRenderer_GetTintG);
  WIESEL_ADD_INTERNAL_CALL(SpriteRenderer_GetTintB);
  WIESEL_ADD_INTERNAL_CALL(SpriteRenderer_GetTintA);
  WIESEL_ADD_INTERNAL_CALL(SpriteRenderer_SetTintR);
  WIESEL_ADD_INTERNAL_CALL(SpriteRenderer_SetTintG);
  WIESEL_ADD_INTERNAL_CALL(SpriteRenderer_SetTintB);
  WIESEL_ADD_INTERNAL_CALL(SpriteRenderer_SetTintA);
  WIESEL_ADD_INTERNAL_CALL(SpriteRenderer_GetSortLayer);
  WIESEL_ADD_INTERNAL_CALL(SpriteRenderer_SetSortLayer);

  // BillboardRenderer
  WIESEL_ADD_INTERNAL_CALL(BillboardRenderer_GetSizeX);
  WIESEL_ADD_INTERNAL_CALL(BillboardRenderer_GetSizeY);
  WIESEL_ADD_INTERNAL_CALL(BillboardRenderer_SetSizeX);
  WIESEL_ADD_INTERNAL_CALL(BillboardRenderer_SetSizeY);
  WIESEL_ADD_INTERNAL_CALL(BillboardRenderer_GetMinSize);
  WIESEL_ADD_INTERNAL_CALL(BillboardRenderer_SetMinSize);
  WIESEL_ADD_INTERNAL_CALL(BillboardRenderer_GetMaxSize);
  WIESEL_ADD_INTERNAL_CALL(BillboardRenderer_SetMaxSize);
  WIESEL_ADD_INTERNAL_CALL(BillboardRenderer_GetPivotX);
  WIESEL_ADD_INTERNAL_CALL(BillboardRenderer_GetPivotY);
  WIESEL_ADD_INTERNAL_CALL(BillboardRenderer_SetPivotX);
  WIESEL_ADD_INTERNAL_CALL(BillboardRenderer_SetPivotY);
  WIESEL_ADD_INTERNAL_CALL(BillboardRenderer_GetTintR);
  WIESEL_ADD_INTERNAL_CALL(BillboardRenderer_GetTintG);
  WIESEL_ADD_INTERNAL_CALL(BillboardRenderer_GetTintB);
  WIESEL_ADD_INTERNAL_CALL(BillboardRenderer_GetTintA);
  WIESEL_ADD_INTERNAL_CALL(BillboardRenderer_SetTintR);
  WIESEL_ADD_INTERNAL_CALL(BillboardRenderer_SetTintG);
  WIESEL_ADD_INTERNAL_CALL(BillboardRenderer_SetTintB);
  WIESEL_ADD_INTERNAL_CALL(BillboardRenderer_SetTintA);
  WIESEL_ADD_INTERNAL_CALL(BillboardRenderer_GetSortLayer);
  WIESEL_ADD_INTERNAL_CALL(BillboardRenderer_SetSortLayer);
  WIESEL_ADD_INTERNAL_CALL(BillboardRenderer_GetOcclusion);
  WIESEL_ADD_INTERNAL_CALL(BillboardRenderer_SetOcclusion);
  WIESEL_ADD_INTERNAL_CALL(BillboardRenderer_GetOccludedAlpha);
  WIESEL_ADD_INTERNAL_CALL(BillboardRenderer_SetOccludedAlpha);
  WIESEL_ADD_INTERNAL_CALL(MeshRenderer_GetEnabled);
  WIESEL_ADD_INTERNAL_CALL(MeshRenderer_SetEnabled);
  WIESEL_ADD_INTERNAL_CALL(MeshRenderer_GetShadows);
  WIESEL_ADD_INTERNAL_CALL(MeshRenderer_SetShadows);
  WIESEL_ADD_INTERNAL_CALL(MeshRenderer_GetOverride);
  WIESEL_ADD_INTERNAL_CALL(MeshRenderer_SetOverride);
  WIESEL_ADD_INTERNAL_CALL(MeshRenderer_ClearOverride);
  WIESEL_ADD_INTERNAL_CALL(MeshRenderer_SetMaterial);
  WIESEL_ADD_INTERNAL_CALL(MeshRenderer_GetMeshIndex);
  WIESEL_ADD_INTERNAL_CALL(MeshRenderer_SetMesh);
  WIESEL_ADD_INTERNAL_CALL(LineRenderer_GetFlag);
  WIESEL_ADD_INTERNAL_CALL(LineRenderer_SetFlag);
  WIESEL_ADD_INTERNAL_CALL(Scene_GetFogNumber);
  WIESEL_ADD_INTERNAL_CALL(Scene_SetFogNumber);
  WIESEL_ADD_INTERNAL_CALL(Scene_GetFogVector);
  WIESEL_ADD_INTERNAL_CALL(Scene_SetFogVector);
  WIESEL_ADD_INTERNAL_CALL(FogVolume_GetEnabled);
  WIESEL_ADD_INTERNAL_CALL(FogVolume_SetEnabled);
  WIESEL_ADD_INTERNAL_CALL(FogVolume_GetNumber);
  WIESEL_ADD_INTERNAL_CALL(FogVolume_SetNumber);
  WIESEL_ADD_INTERNAL_CALL(FogVolume_GetVector);
  WIESEL_ADD_INTERNAL_CALL(FogVolume_SetVector);
  WIESEL_ADD_INTERNAL_CALL(LineRenderer_GetWidth);
  WIESEL_ADD_INTERNAL_CALL(LineRenderer_SetWidth);
  WIESEL_ADD_INTERNAL_CALL(LineRenderer_GetGlow);
  WIESEL_ADD_INTERNAL_CALL(LineRenderer_SetGlow);
  WIESEL_ADD_INTERNAL_CALL(LineRenderer_SetTint);
  WIESEL_ADD_INTERNAL_CALL(LineRenderer_GetPointCount);
  WIESEL_ADD_INTERNAL_CALL(LineRenderer_GetPoint);
  WIESEL_ADD_INTERNAL_CALL(LineRenderer_SetPoint);
  WIESEL_ADD_INTERNAL_CALL(LineRenderer_SetPoints);
  WIESEL_ADD_INTERNAL_CALL(ParticleEmitter_Play);
  WIESEL_ADD_INTERNAL_CALL(ParticleEmitter_Pause);
  WIESEL_ADD_INTERNAL_CALL(ParticleEmitter_Stop);
  WIESEL_ADD_INTERNAL_CALL(ParticleEmitter_Clear);
  WIESEL_ADD_INTERNAL_CALL(ParticleEmitter_Restart);
  WIESEL_ADD_INTERNAL_CALL(ParticleEmitter_Emit);
  WIESEL_ADD_INTERNAL_CALL(ParticleEmitter_GetIsEmitting);
  WIESEL_ADD_INTERNAL_CALL(ParticleEmitter_GetIsPaused);
  WIESEL_ADD_INTERNAL_CALL(ParticleEmitter_GetIsAlive);
  WIESEL_ADD_INTERNAL_CALL(ParticleEmitter_GetParticleCount);
  WIESEL_ADD_INTERNAL_CALL(ParticleEmitter_GetEffect);
  WIESEL_ADD_INTERNAL_CALL(ParticleEmitter_SetEffect);
  WIESEL_ADD_INTERNAL_CALL(ParticleEmitter_GetPlayOnStart);
  WIESEL_ADD_INTERNAL_CALL(ParticleEmitter_SetPlayOnStart);
  WIESEL_ADD_INTERNAL_CALL(ParticleEmitter_GetRateScale);
  WIESEL_ADD_INTERNAL_CALL(ParticleEmitter_SetRateScale);
  WIESEL_ADD_INTERNAL_CALL(ParticleEmitter_GetTintR);
  WIESEL_ADD_INTERNAL_CALL(ParticleEmitter_GetTintG);
  WIESEL_ADD_INTERNAL_CALL(ParticleEmitter_GetTintB);
  WIESEL_ADD_INTERNAL_CALL(ParticleEmitter_GetTintA);
  WIESEL_ADD_INTERNAL_CALL(ParticleEmitter_SetTint);
  WIESEL_ADD_INTERNAL_CALL(Particles_PlayAt);
  WIESEL_ADD_INTERNAL_CALL(Particles_EmitAt);
  WIESEL_ADD_INTERNAL_CALL(Particles_GetDropCount);
  WIESEL_ADD_INTERNAL_CALL(Particles_ResetDropStats);

  // BillboardText
  WIESEL_ADD_INTERNAL_CALL(BillboardText_GetText);
  WIESEL_ADD_INTERNAL_CALL(BillboardText_SetText);
  WIESEL_ADD_INTERNAL_CALL(BillboardText_GetFontHandle);
  WIESEL_ADD_INTERNAL_CALL(BillboardText_SetFontHandle);
  WIESEL_ADD_INTERNAL_CALL(BillboardText_GetFontSize);
  WIESEL_ADD_INTERNAL_CALL(BillboardText_SetFontSize);
  WIESEL_ADD_INTERNAL_CALL(BillboardText_GetColorR);
  WIESEL_ADD_INTERNAL_CALL(BillboardText_GetColorG);
  WIESEL_ADD_INTERNAL_CALL(BillboardText_GetColorB);
  WIESEL_ADD_INTERNAL_CALL(BillboardText_GetColorA);
  WIESEL_ADD_INTERNAL_CALL(BillboardText_SetColorR);
  WIESEL_ADD_INTERNAL_CALL(BillboardText_SetColorG);
  WIESEL_ADD_INTERNAL_CALL(BillboardText_SetColorB);
  WIESEL_ADD_INTERNAL_CALL(BillboardText_SetColorA);
  WIESEL_ADD_INTERNAL_CALL(BillboardText_GetAlignment);
  WIESEL_ADD_INTERNAL_CALL(BillboardText_SetAlignment);
  WIESEL_ADD_INTERNAL_CALL(BillboardText_GetMinSize);
  WIESEL_ADD_INTERNAL_CALL(BillboardText_SetMinSize);
  WIESEL_ADD_INTERNAL_CALL(BillboardText_GetMaxSize);
  WIESEL_ADD_INTERNAL_CALL(BillboardText_SetMaxSize);
  WIESEL_ADD_INTERNAL_CALL(BillboardText_GetSortLayer);
  WIESEL_ADD_INTERNAL_CALL(BillboardText_SetSortLayer);
  WIESEL_ADD_INTERNAL_CALL(BillboardText_GetOcclusion);
  WIESEL_ADD_INTERNAL_CALL(BillboardText_SetOcclusion);
  WIESEL_ADD_INTERNAL_CALL(BillboardText_GetOccludedAlpha);
  WIESEL_ADD_INTERNAL_CALL(BillboardText_SetOccludedAlpha);

  // SpriteAnimator

  WIESEL_ADD_INTERNAL_CALL(AudioSource_Play);
  WIESEL_ADD_INTERNAL_CALL(AudioSource_PlayClip);
  WIESEL_ADD_INTERNAL_CALL(AudioSource_Stop);
  WIESEL_ADD_INTERNAL_CALL(AudioSource_GetIsPlaying);
  WIESEL_ADD_INTERNAL_CALL(AudioSource_GetVolume);
  WIESEL_ADD_INTERNAL_CALL(AudioSource_SetVolume);
  WIESEL_ADD_INTERNAL_CALL(AudioSource_GetPitch);
  WIESEL_ADD_INTERNAL_CALL(AudioSource_SetPitch);
  WIESEL_ADD_INTERNAL_CALL(AudioSource_GetLoop);
  WIESEL_ADD_INTERNAL_CALL(AudioSource_SetLoop);
  WIESEL_ADD_INTERNAL_CALL(AudioSource_GetMute);
  WIESEL_ADD_INTERNAL_CALL(AudioSource_SetMute);
  WIESEL_ADD_INTERNAL_CALL(AudioSource_GetSpatialBlend);
  WIESEL_ADD_INTERNAL_CALL(AudioSource_SetSpatialBlend);

  WIESEL_ADD_INTERNAL_CALL(Audio_StartClip);
  WIESEL_ADD_INTERNAL_CALL(Audio_PlayAtClip);
  WIESEL_ADD_INTERNAL_CALL(Audio_PreloadClip);
  WIESEL_ADD_INTERNAL_CALL(Audio_StopVoice);
  WIESEL_ADD_INTERNAL_CALL(Audio_IsVoicePlaying);
  WIESEL_ADD_INTERNAL_CALL(Audio_GetVoiceVolume);
  WIESEL_ADD_INTERNAL_CALL(Audio_SetVoiceVolume);
  WIESEL_ADD_INTERNAL_CALL(Audio_GetVoicePitch);
  WIESEL_ADD_INTERNAL_CALL(Audio_SetVoicePitch);
  WIESEL_ADD_INTERNAL_CALL(Audio_GetVoicePan);
  WIESEL_ADD_INTERNAL_CALL(Audio_SetVoicePan);
  WIESEL_ADD_INTERNAL_CALL(Audio_PlayMusicClip);
  WIESEL_ADD_INTERNAL_CALL(Audio_StopMusic);
  WIESEL_ADD_INTERNAL_CALL(Audio_SetMusicLevel);
  WIESEL_ADD_INTERNAL_CALL(Audio_GetMusicLevel);
  WIESEL_ADD_INTERNAL_CALL(Audio_SetMusicCutoff);
  WIESEL_ADD_INTERNAL_CALL(Audio_GetMusicCutoff);
  WIESEL_ADD_INTERNAL_CALL(Audio_SetMasterVolume);
  WIESEL_ADD_INTERNAL_CALL(Audio_GetMasterVolume);
  WIESEL_ADD_INTERNAL_CALL(Audio_SetSFXVolume);
  WIESEL_ADD_INTERNAL_CALL(Audio_GetSFXVolume);
  WIESEL_ADD_INTERNAL_CALL(Audio_SetMusicVolume);
  WIESEL_ADD_INTERNAL_CALL(Audio_GetMusicVolume);

  WIESEL_ADD_INTERNAL_CALL(ConsoleManager_RegisterCommand);
  WIESEL_ADD_INTERNAL_CALL(ConsoleManager_GetCheats);
  WIESEL_ADD_INTERNAL_CALL(ConsoleManager_SetCheats);
  WIESEL_ADD_INTERNAL_CALL(ConsoleManager_GetCheatsUsed);
  WIESEL_ADD_INTERNAL_CALL(ConsoleManager_ResetCheats);
  WIESEL_ADD_INTERNAL_CALL(ConsoleManager_UnregisterCommand);
  WIESEL_ADD_INTERNAL_CALL(ConsoleManager_Execute);
  WIESEL_ADD_INTERNAL_CALL(CommandContext_Int);
  WIESEL_ADD_INTERNAL_CALL(CommandContext_Float);
  WIESEL_ADD_INTERNAL_CALL(CommandContext_Bool);
  WIESEL_ADD_INTERNAL_CALL(CommandContext_String);
  WIESEL_ADD_INTERNAL_CALL(CommandContext_Vec2);
  WIESEL_ADD_INTERNAL_CALL(CommandContext_Vec3);
  WIESEL_ADD_INTERNAL_CALL(CommandContext_Vec4);
  WIESEL_ADD_INTERNAL_CALL(CommandContext_Has);
  WIESEL_ADD_INTERNAL_CALL(Debug_Log);
  WIESEL_ADD_INTERNAL_CALL(Debug_LogWarning);
  WIESEL_ADD_INTERNAL_CALL(Debug_LogError);

  // UIDocument
  WIESEL_ADD_INTERNAL_CALL(UIDocument_SetInt);
  WIESEL_ADD_INTERNAL_CALL(UIDocument_GetInt);
  WIESEL_ADD_INTERNAL_CALL(UIDocument_SetFloat);
  WIESEL_ADD_INTERNAL_CALL(UIDocument_GetFloat);
  WIESEL_ADD_INTERNAL_CALL(UIDocument_SetString);
  WIESEL_ADD_INTERNAL_CALL(UIDocument_GetString);
  WIESEL_ADD_INTERNAL_CALL(UIDocument_SetBool);
  WIESEL_ADD_INTERNAL_CALL(UIDocument_GetBool);
  WIESEL_ADD_INTERNAL_CALL(UIDocument_SetVisible);
  WIESEL_ADD_INTERNAL_CALL(UIDocument_GetVisible);

  // Cursor
  WIESEL_ADD_INTERNAL_CALL(Cursor_SetState);
  WIESEL_ADD_INTERNAL_CALL(Cursor_GetState);

  // Settings
  WIESEL_ADD_INTERNAL_CALL(Settings_GetVSync);
  WIESEL_ADD_INTERNAL_CALL(Settings_SetVSync);
  WIESEL_ADD_INTERNAL_CALL(Settings_GetSSAO);
  WIESEL_ADD_INTERNAL_CALL(Settings_SetSSAO);
  WIESEL_ADD_INTERNAL_CALL(Settings_GetReflections);
  WIESEL_ADD_INTERNAL_CALL(Settings_SetReflections);
  WIESEL_ADD_INTERNAL_CALL(Settings_GetParticleLights);
  WIESEL_ADD_INTERNAL_CALL(Settings_SetParticleLights);
  WIESEL_ADD_INTERNAL_CALL(Settings_GetBloom);
  WIESEL_ADD_INTERNAL_CALL(Settings_SetBloom);
  WIESEL_ADD_INTERNAL_CALL(Settings_GetMotionBlur);
  WIESEL_ADD_INTERNAL_CALL(Settings_SetMotionBlur);
  WIESEL_ADD_INTERNAL_CALL(Settings_GetShadows);
  WIESEL_ADD_INTERNAL_CALL(Settings_SetShadows);
  WIESEL_ADD_INTERNAL_CALL(Settings_GetRTShadows);
  WIESEL_ADD_INTERNAL_CALL(Settings_SetRTShadows);
  WIESEL_ADD_INTERNAL_CALL(Settings_IsRTSupported);
  WIESEL_ADD_INTERNAL_CALL(Settings_IsMobile);
  WIESEL_ADD_INTERNAL_CALL(Settings_GetAAMode);
  WIESEL_ADD_INTERNAL_CALL(Settings_SetAAMode);
  WIESEL_ADD_INTERNAL_CALL(Settings_GetBloomIntensity);
  WIESEL_ADD_INTERNAL_CALL(Settings_SetBloomIntensity);
  WIESEL_ADD_INTERNAL_CALL(Settings_GetMotionBlurStrength);
  WIESEL_ADD_INTERNAL_CALL(Settings_SetMotionBlurStrength);
  WIESEL_ADD_INTERNAL_CALL(Settings_GetMasterVolume);
  WIESEL_ADD_INTERNAL_CALL(Settings_SetMasterVolume);
  WIESEL_ADD_INTERNAL_CALL(Settings_GetMusicVolume);
  WIESEL_ADD_INTERNAL_CALL(Settings_SetMusicVolume);
  WIESEL_ADD_INTERNAL_CALL(Settings_GetSFXVolume);
  WIESEL_ADD_INTERNAL_CALL(Settings_SetSFXVolume);
  WIESEL_ADD_INTERNAL_CALL(Settings_GetShadowQuality);
  WIESEL_ADD_INTERNAL_CALL(Settings_SetShadowQuality);
  WIESEL_ADD_INTERNAL_CALL(Settings_GetAnisotropicFiltering);
  WIESEL_ADD_INTERNAL_CALL(Settings_SetAnisotropicFiltering);
  WIESEL_ADD_INTERNAL_CALL(Settings_GetTextureQuality);
  WIESEL_ADD_INTERNAL_CALL(Settings_SetTextureQuality);
  WIESEL_ADD_INTERNAL_CALL(Settings_GetCharacterTextureQuality);
  WIESEL_ADD_INTERNAL_CALL(Settings_SetCharacterTextureQuality);
  WIESEL_ADD_INTERNAL_CALL(Settings_GetRenderScale);
  WIESEL_ADD_INTERNAL_CALL(Settings_SetRenderScale);
  WIESEL_ADD_INTERNAL_CALL(Settings_GetLodPixelError);
  WIESEL_ADD_INTERNAL_CALL(Settings_SetLodPixelError);
  WIESEL_ADD_INTERNAL_CALL(Settings_GetFog);
  WIESEL_ADD_INTERNAL_CALL(Settings_SetFog);
  WIESEL_ADD_INTERNAL_CALL(Settings_GetFrameLimit);
  WIESEL_ADD_INTERNAL_CALL(Settings_SetFrameLimit);
  WIESEL_ADD_INTERNAL_CALL(Settings_GetWindowMode);
  WIESEL_ADD_INTERNAL_CALL(Settings_SetWindowMode);
  WIESEL_ADD_INTERNAL_CALL(Settings_ApplyPreset);
  WIESEL_ADD_INTERNAL_CALL(Settings_GetRecommendedPreset);

  // Networking
  WIESEL_ADD_INTERNAL_CALL(Network_StartServer);
  WIESEL_ADD_INTERNAL_CALL(Network_StopServer);
  WIESEL_ADD_INTERNAL_CALL(Network_ConnectToServer);
  WIESEL_ADD_INTERNAL_CALL(Network_Disconnect);
  WIESEL_ADD_INTERNAL_CALL(Network_IsServer);
  WIESEL_ADD_INTERNAL_CALL(Network_IsClient);
  WIESEL_ADD_INTERNAL_CALL(Network_IsConnected);
  WIESEL_ADD_INTERNAL_CALL(Network_GetRole);
  WIESEL_ADD_INTERNAL_CALL(Network_SetTickRate);
  WIESEL_ADD_INTERNAL_CALL(Network_GetTickRate);
  WIESEL_ADD_INTERNAL_CALL(Network_GetLocalSessionId);
  WIESEL_ADD_INTERNAL_CALL(NetworkIdentity_GetNetId);
  WIESEL_ADD_INTERNAL_CALL(NetworkIdentity_GetAuthority);
  WIESEL_ADD_INTERNAL_CALL(NetworkIdentity_GetOwnerSessionId);
  WIESEL_ADD_INTERNAL_CALL(NetworkIdentity_SetOwnerSessionId);
  WIESEL_ADD_INTERNAL_CALL(NetworkIdentity_SetAuthority);
  WIESEL_ADD_INTERNAL_CALL(NetworkSceneManager_LoadScene);
  WIESEL_ADD_INTERNAL_CALL(NetworkSceneManager_LoadSceneWithLoading);
  WIESEL_ADD_INTERNAL_CALL(Network_SendServerRpc);
  WIESEL_ADD_INTERNAL_CALL(Network_SendClientRpc);
  WIESEL_ADD_INTERNAL_CALL(Network_SetPredictionBlend);
  WIESEL_ADD_INTERNAL_CALL(Network_SetPredictionSnapDistance);
  WIESEL_ADD_INTERNAL_CALL(Network_SetSyncVar);
  WIESEL_ADD_INTERNAL_CALL(Network_GetSyncVar);
  RegisterMatchmakingInternalCalls();
  WIESEL_ADD_INTERNAL_CALL(Files_ReadText);
  WIESEL_ADD_INTERNAL_CALL(Files_Exists);
  WIESEL_ADD_INTERNAL_CALL(Files_GetModifiedTime);
  WIESEL_ADD_INTERNAL_CALL(TextAsset_ReadText);
  WIESEL_ADD_INTERNAL_CALL(TextAsset_GetModifiedTime);
  WIESEL_ADD_INTERNAL_CALL(Files_WriteText);
  WIESEL_ADD_INTERNAL_CALL(Files_ReadBytes);
  WIESEL_ADD_INTERNAL_CALL(Files_WriteBytes);
  WIESEL_ADD_INTERNAL_CALL(Files_List);
  WIESEL_ADD_INTERNAL_CALL(Files_ShowFolder);
  WIESEL_ADD_INTERNAL_CALL(Trails_Begin);
  WIESEL_ADD_INTERNAL_CALL(Trails_Append);
  WIESEL_ADD_INTERNAL_CALL(Trails_Stop);
  WIESEL_ADD_INTERNAL_CALL(Trails_Clear);
  WIESEL_ADD_INTERNAL_CALL(Trails_IsAlive);
  WIESEL_ADD_INTERNAL_CALL(Trails_GetCount);
  WIESEL_ADD_INTERNAL_CALL(Model_GetNodePose);
  WIESEL_ADD_INTERNAL_CALL(Entity_GetModelNodePose);
  WIESEL_ADD_INTERNAL_CALL(Files_Delete);
}

}  // namespace wiesel
