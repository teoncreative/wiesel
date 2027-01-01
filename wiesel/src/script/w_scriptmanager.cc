//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "script/w_scriptmanager.h"
#include "events/w_appevents.h"
#include "game/w_compatibility.h"
#include "networking/w_matchmaking.h"

#include <SDL3/SDL_messagebox.h>
#include <imgui.h>
#include <mono/metadata/mono-gc.h>
#include <mono/utils/mono-logger.h>
#include <urkern/platform.h>
#include "asset/w_asset_manager.h"
#include "audio/w_audio.h"
#include "behavior/w_behavior.h"
#include "game/w_game_loader.h"
#include "game/w_script_protection.h"
#include "input/w_input.h"
#include "mono_wrappers.h"
#include "networking/w_replication_types.h"
#include "particles/w_line_renderer.h"
#include "scene/w_fog.h"
#include "particles/w_particle_component.h"
#include "physics/w_character_controller.h"
#include "physics/w_collider.h"
#include "physics/w_constraint.h"
#include "physics/w_physics_world.h"
#include "physics/w_rigidbody.h"
#include "rendering/w_billboard_renderer.h"
#include "rendering/w_billboard_text.h"
#include "rendering/w_mesh.h"
#include "rendering/w_sprite.h"
#include "scene/w_component_registry.h"
#include "scene/w_entity.h"
#include "scene/w_prefab.h"
#include "scene/w_scene.h"
#include "scene/w_scene_manager.h"
#include "script/mono/w_monobehavior.h"
#include "script/w_asset_catalog.h"
#include "script/w_scriptglue.h"
#include "ui/w_canvas.h"
#include "ui/w_ui_document.h"
#include "util/w_build_info.h"
#include "util/w_git.h"
#include "util/w_logger.h"
#include "util/w_platform.h"
#include "util/w_utils.h"
#include "w_engine.h"

namespace wiesel {

static constexpr const char* kCoreDllPath = "./Core.dll";
static constexpr const char* kAppDllPath = "./App.dll";

// Where to load an assembly from. Scripts are compiled into the working
// directory. An exported game has them next to its executable and may be
// started from anywhere.
static std::string AssemblyPath(const char* path) {
  if (!Engine::properties().is_exported) {
    return path;
  }
  return (urkern::GetExecutableDirectory() /
          std::filesystem::path(path).filename())
      .string();
}

#ifdef WIESEL_PHONE
// Nothing may be compiled while running there. The machine code of all scripts
// and the class library is linked into the program, see runtime/ios.cmake.
extern "C" void mono_icall_table_init();
extern "C" void WieselRegisterMachineCode();
const void* const* MonoFunctionsIos();
#endif

// The machine code of an exported game's scripts, if it has any.
static std::string MachineCodePath() {
  return AssemblyPath(kAppDllPath) + kMachineCodeExtension;
}

// Mono takes no machine code that does not fit, and goes on without a word.
static bool s_machine_code_refused = false;

// With MONO_LOG_LEVEL and MONO_LOG_MASK set, everything they ask for goes into
// the log.
static void LogFromMono(const char* domain, const char* level,
                        const char* message, mono_bool fatal,
                        void* user_data) {
  const std::string_view text = message;
  if (text.find("is unusable") != std::string_view::npos) {
    s_machine_code_refused = true;
    LOG_ERROR("Mono: {}", text);
  } else if (std::getenv("MONO_LOG_LEVEL")) {
    LOG_INFO("Mono: {}", text);
  }
}

// Read a public string-valued property off a C# object (Message /
// StackTrace on System.Exception) and return its UTF-8 contents.
static std::string GetMonoStringProperty(MonoObject* obj,
                                         const char* prop_name) {
  if (!obj) {
    return {};
  }
  MonoClass* klass = mono_object_get_class(obj);
  MonoProperty* prop = mono_class_get_property_from_name(klass, prop_name);
  if (!prop) {
    return {};
  }
  MonoObject* exc = nullptr;
  MonoObject* value = mono_property_get_value(prop, obj, nullptr, &exc);
  if (exc || !value) {
    return {};
  }
  MonoString* str = reinterpret_cast<MonoString*>(value);
  char* c = mono_string_to_utf8(str);
  std::string out = c ? c : "";
  mono_free(c);
  return out;
}

// Read a public object-valued property, for walking InnerException.
static MonoObject* GetMonoObjectProperty(MonoObject* obj,
                                         const char* prop_name) {
  if (!obj) {
    return nullptr;
  }
  MonoClass* klass = mono_object_get_class(obj);
  MonoProperty* prop = mono_class_get_property_from_name(klass, prop_name);
  if (!prop) {
    return nullptr;
  }
  MonoObject* exc = nullptr;
  MonoObject* value = mono_property_get_value(prop, obj, nullptr, &exc);
  if (exc) {
    return nullptr;
  }
  return value;
}

// Type name plus message, then the same again for each InnerException.
//
// Without the chain, the most common script failure reads as "The type
// initializer for 'X' threw an exception" and nothing else, which names the
// victim rather than the cause. The cause is always one level down.
static std::string DescribeException(MonoObject* exception) {
  constexpr int kMaxDepth = 5;
  std::string out;

  MonoObject* current = exception;
  for (int depth = 0; current && depth < kMaxDepth; depth++) {
    MonoClass* klass = mono_object_get_class(current);
    const char* type_name = klass ? mono_class_get_name(klass) : nullptr;
    std::string message = GetMonoStringProperty(current, "Message");
    if (message.empty()) {
      MonoString* exc_str = mono_object_to_string(current, nullptr);
      if (exc_str) {
        char* cstr = mono_string_to_utf8(exc_str);
        message = cstr ? cstr : "";
        mono_free(cstr);
      }
    }

    if (!out.empty()) {
      out += "\n  caused by: ";
    }
    if (type_name) {
      out += std::string(type_name) + ": ";
    }
    out += message;

    current = GetMonoObjectProperty(current, "InnerException");
  }

  return out;
}

std::string ToString(MonoString* text) {
  if (!text) {
    return "";
  }
  char* utf8 = mono_string_to_utf8(text);
  std::string out = utf8 ? utf8 : "";
  mono_free(utf8);
  return out;
}

MonoObject* InvokeSafe(MonoMethod* method, MonoObject* obj, void** args,
                       bool* had_exception) {
  MonoObject* exception = nullptr;
  MonoObject* result = mono_runtime_invoke(method, obj, args, &exception);
  if (exception) {
    std::string message = DescribeException(exception);
    std::string trace = GetMonoStringProperty(exception, "StackTrace");
    // The outer frame of a type initializer failure carries no trace of its
    // own, so fall through to the exception that actually threw.
    if (trace.empty()) {
      MonoObject* inner = GetMonoObjectProperty(exception, "InnerException");
      if (inner) {
        trace = GetMonoStringProperty(inner, "StackTrace");
      }
    }
    DeveloperConsole::Get().LogError(
        "C# Exception: " + message, std::move(trace));
    if (had_exception) {
      *had_exception = true;
    }
    return nullptr;
  }
  return result;
}

static std::vector<std::filesystem::path> s_assembly_search_paths;

static MonoAssembly* AssemblyPreloadHook(MonoAssemblyName* aname,
                                         char** /*assemblies_path*/,
                                         void* /*user_data*/) {
  const char* name = mono_assembly_name_get_name(aname);
  if (!name) {
    return nullptr;
  }

  std::string dll_name = std::string(name) + ".dll";

  for (const auto& dir : s_assembly_search_paths) {
    std::filesystem::path candidate = dir / dll_name;
    if (std::filesystem::exists(candidate)) {
      MonoImageOpenStatus status;
      MonoAssembly* assembly =
          mono_assembly_open(candidate.string().c_str(), &status);
      if (assembly && status == MONO_IMAGE_OK) {
        LOG_INFO("Assembly resolved: {} -> {}", name, candidate.string());
        return assembly;
      }
    }
  }

  return nullptr;
}

ScriptInstance::ScriptInstance(std::shared_ptr<ScriptData> data,
                               MonoBehavior* behavior) {
  behavior_ = behavior;
  script_data_ = data;
  ScriptManager& script_manager = Engine::script_manager();
  if (!script_manager.loaded()) {
    DCON_LOG_ERROR(
        "ScriptManager was not fully loaded, Script '{}' will be disabled.",
        behavior->GetName());
    errored_ = true;
    Detach();
    return;
  }
  handle_ = mono_object_new(Engine::script_manager().app_domain(),
                            data->mono_class());

  // Before the constructor, so that GetComponent and the like work in there.
  MonoObject* entity_obj = Engine::script_manager().CreateCSharpEntity(
      behavior->scene(), behavior->handle());
  MonoClassField* field = mono_class_get_field_from_name(
      Engine::script_manager().behavior_class(), "Entity");
  mono_field_set_value(handle_, field, entity_obj);

  mono_runtime_object_init(handle_);
  gc_handle_ = mono_gchandle_new(handle_, true);
}

ScriptInstance::~ScriptInstance() {
  if (detached_) {
    return;  // Domain was unloaded, nothing to clean up
  }
  mono_gchandle_free(gc_handle_);
}

void ScriptInstance::Detach() {
  detached_ = true;
}

void ScriptInstance::OnStart() {
  UpdateAttachments();

  // Bind NetworkVariable<T> fields before user's OnStart
  for (const auto& field_name : script_data_->network_var_fields_) {
    MonoClassField* field = mono_class_get_field_from_name(
        script_data_->mono_class(), field_name.c_str());
    if (!field) {
      continue;
    }

    // Get the NetworkVariable instance from the behavior object
    MonoObject* net_var = nullptr;
    mono_field_get_value(handle_, field, &net_var);
    if (!net_var) {
      continue;
    }

    // Call Bind(owner, fieldName) on the NetworkVariable instance
    MonoClass* net_var_class = mono_object_get_class(net_var);
    MonoMethod* bind_method =
        mono_class_get_method_from_name(net_var_class, "Bind", 2);
    if (bind_method) {
      MonoString* mono_name =
          mono_string_new(mono_domain_get(), field_name.c_str());
      void* args[2] = {handle_, mono_name};
      InvokeSafe(bind_method, net_var, args, &errored_);
    }
  }

  if (!script_data_->on_start_method()) {
    return;
  }
  InvokeSafe(script_data_->on_start_method(), handle_, nullptr, &errored_);
  if (errored_) {
    OnDisable();
  }
}

bool ScriptInstance::OnLateUpdate(float_t delta_time) {
  // A script that has not had its first OnUpdate has not started yet.
  if (errored_ || !has_started_ || !script_data_->on_late_update_method_) {
    return false;
  }
  mono_domain_set(Engine::script_manager().app_domain(), true);
  void* args[1];
  args[0] = &delta_time;
  InvokeSafe(script_data_->on_late_update_method_, handle_, args, &errored_);
  if (errored_) {
    OnDisable();
  }
  return true;
}

void ScriptInstance::OnUpdate(float_t delta_time) {
  PROFILE_ZONE_SCOPED_N("ScriptInstance::OnUpdate");
  if (errored_) {
    return;
  }

  if (!has_started_) {
    OnStart();
    has_started_ = true;
    if (errored_) {
      return;
    }
  }

  if (!script_data_->on_update_method()) {
    return;
  }
  mono_domain_set(Engine::script_manager().app_domain(), true);
  void* args[1];
  args[0] = &delta_time;
  InvokeSafe(script_data_->on_update_method(), handle_, args, &errored_);
  if (errored_) {
    OnDisable();
  }
}

bool ScriptInstance::OnKeyPressed(KeyPressedEvent& event) {
  if (errored_ || !script_data_->on_key_pressed_method()) {
    return false;
  }
  mono_domain_set(Engine::script_manager().app_domain(), true);
  void* args[2];
  int32_t keyCode = event.GetKeyCode();
  bool repeat = event.IsRepeat();
  args[0] = &keyCode;
  args[1] = &repeat;
  MonoObject* data = InvokeSafe(script_data_->on_key_pressed_method(), handle_,
                                args, &errored_);
  if (!data) {
    return false;
  }
  return *(bool*)mono_object_unbox(data);
}

bool ScriptInstance::OnKeyReleased(KeyReleasedEvent& event) {
  if (errored_ || !script_data_->on_key_released_method()) {
    return false;
  }
  mono_domain_set(Engine::script_manager().app_domain(), true);
  void* args[1];
  int32_t keyCode = event.GetKeyCode();
  args[0] = &keyCode;
  MonoObject* data = InvokeSafe(script_data_->on_key_released_method(), handle_,
                                args, &errored_);
  if (!data) {
    return false;
  }
  return *(bool*)mono_object_unbox(data);
}

bool ScriptInstance::OnMouseMoved(MouseMovedEvent& event) {
  if (errored_ || !script_data_->on_mouse_moved_method()) {
    return false;
  }
  mono_domain_set(Engine::script_manager().app_domain(), true);
  void* args[3];
  float x = event.GetX();
  float y = event.GetY();
  int32_t cursorMode = event.GetCursorMode();
  args[0] = &x;
  args[1] = &y;
  args[2] = &cursorMode;
  MonoObject* data = InvokeSafe(script_data_->on_mouse_moved_method(), handle_,
                                args, &errored_);
  if (!data) {
    return false;
  }
  return *(bool*)mono_object_unbox(data);
}

void ScriptInstance::OnTriggerEnter(entt::entity other) {
  if (errored_ || !script_data_->on_trigger_enter_method()) {
    return;
  }
  mono_domain_set(Engine::script_manager().app_domain(), true);
  MonoObject* entity_obj =
      Engine::script_manager().CreateCSharpEntity(behavior_->scene(), other);
  void* args[1] = {entity_obj};
  InvokeSafe(script_data_->on_trigger_enter_method(), handle_, args, &errored_);
}

void ScriptInstance::OnTriggerStay(entt::entity other) {
  if (errored_ || !script_data_->on_trigger_stay_method()) {
    return;
  }
  mono_domain_set(Engine::script_manager().app_domain(), true);
  MonoObject* entity_obj =
      Engine::script_manager().CreateCSharpEntity(behavior_->scene(), other);
  void* args[1] = {entity_obj};
  InvokeSafe(script_data_->on_trigger_stay_method(), handle_, args, &errored_);
}

void ScriptInstance::OnTriggerExit(entt::entity other) {
  if (errored_ || !script_data_->on_trigger_exit_method()) {
    return;
  }
  mono_domain_set(Engine::script_manager().app_domain(), true);
  MonoObject* entity_obj =
      Engine::script_manager().CreateCSharpEntity(behavior_->scene(), other);
  void* args[1] = {entity_obj};
  InvokeSafe(script_data_->on_trigger_exit_method(), handle_, args, &errored_);
}

void ScriptInstance::OnCollisionEnter(entt::entity other) {
  if (errored_ || !script_data_->on_collision_enter_method()) {
    return;
  }
  mono_domain_set(Engine::script_manager().app_domain(), true);
  MonoObject* entity_obj =
      Engine::script_manager().CreateCSharpEntity(behavior_->scene(), other);
  void* args[1] = {entity_obj};
  InvokeSafe(script_data_->on_collision_enter_method(), handle_, args,
             &errored_);
}

void ScriptInstance::OnCollisionEnterContact(entt::entity other,
                                             const glm::vec3& point,
                                             const glm::vec3& normal,
                                             float impulse) {
  if (errored_ || !script_data_->on_collision_enter_contact_method()) {
    return;
  }
  ScriptManager& manager = Engine::script_manager();
  mono_domain_set(manager.app_domain(), true);

  MonoObject* entity_obj =
      manager.CreateCSharpEntity(behavior_->scene(), other);

  auto make_vector3f = [&manager](const glm::vec3& v) -> MonoObject* {
    MonoObject* obj =
        mono_object_new(manager.app_domain(), manager.vector3f_class());
    float x = v.x;
    float y = v.y;
    float z = v.z;
    void* ctor_args[3] = {&x, &y, &z};
    MonoMethod* ctor =
        mono_class_get_method_from_name(manager.vector3f_class(), ".ctor", 3);
    mono_runtime_invoke(ctor, obj, ctor_args, nullptr);
    return obj;
  };

  MonoObject* point_obj = make_vector3f(point);
  MonoObject* normal_obj = make_vector3f(normal);

  void* args[4] = {entity_obj, point_obj, normal_obj, &impulse};
  InvokeSafe(script_data_->on_collision_enter_contact_method(), handle_, args,
             &errored_);
}

void ScriptInstance::OnCollisionStay(entt::entity other) {
  if (errored_ || !script_data_->on_collision_stay_method()) {
    return;
  }
  mono_domain_set(Engine::script_manager().app_domain(), true);
  MonoObject* entity_obj =
      Engine::script_manager().CreateCSharpEntity(behavior_->scene(), other);
  void* args[1] = {entity_obj};
  InvokeSafe(script_data_->on_collision_stay_method(), handle_, args,
             &errored_);
}

void ScriptInstance::OnCollisionExit(entt::entity other) {
  if (errored_ || !script_data_->on_collision_exit_method()) {
    return;
  }
  mono_domain_set(Engine::script_manager().app_domain(), true);
  MonoObject* entity_obj =
      Engine::script_manager().CreateCSharpEntity(behavior_->scene(), other);
  void* args[1] = {entity_obj};
  InvokeSafe(script_data_->on_collision_exit_method(), handle_, args,
             &errored_);
}

void ScriptInstance::OnDisable() {
  if (!script_data_->on_disable_method()) {
    return;
  }
  // Don't pass errored_ - OnDisable is a best-effort cleanup,
  // we don't want a failure here to block OnDestroy.
  InvokeSafe(script_data_->on_disable_method(), handle_, nullptr);
}

void ScriptInstance::OnDestroy() {
  if (errored_) {
    return;
  }
  if (behavior_->IsEnabled()) {
    OnDisable();
  }
  if (script_data_->on_destroy_method()) {
    InvokeSafe(script_data_->on_destroy_method(), handle_, nullptr);
  }
}

bool ScriptInstance::OnPointerClick(float x, float y) {
  if (errored_ || !script_data_->on_pointer_click_method()) {
    return false;
  }
  void* args[2] = {&x, &y};
  MonoObject* result = InvokeSafe(script_data_->on_pointer_click_method(),
                                  handle_, args, &errored_);
  if (!result) {
    return false;
  }
  return *(bool*)mono_object_unbox(result);
}

bool ScriptInstance::OnPointerDown(float x, float y) {
  if (errored_ || !script_data_->on_pointer_down_method()) {
    return false;
  }
  void* args[2] = {&x, &y};
  MonoObject* result = InvokeSafe(script_data_->on_pointer_down_method(),
                                  handle_, args, &errored_);
  if (!result) {
    return false;
  }
  return *(bool*)mono_object_unbox(result);
}

bool ScriptInstance::OnPointerUp(float x, float y) {
  if (errored_ || !script_data_->on_pointer_up_method()) {
    return false;
  }
  void* args[2] = {&x, &y};
  MonoObject* result = InvokeSafe(script_data_->on_pointer_up_method(), handle_,
                                  args, &errored_);
  if (!result) {
    return false;
  }
  return *(bool*)mono_object_unbox(result);
}

void ScriptInstance::OnPointerEnter() {
  if (errored_ || !script_data_->on_pointer_enter_method()) {
    return;
  }
  InvokeSafe(script_data_->on_pointer_enter_method(), handle_, nullptr,
             &errored_);
}

void ScriptInstance::OnPointerExit() {
  if (errored_ || !script_data_->on_pointer_exit_method()) {
    return;
  }
  InvokeSafe(script_data_->on_pointer_exit_method(), handle_, nullptr,
             &errored_);
}

void ScriptInstance::OnSelect() {
  if (errored_ || !script_data_->on_select_method()) {
    return;
  }
  InvokeSafe(script_data_->on_select_method(), handle_, nullptr, &errored_);
}

void ScriptInstance::OnDeselect() {
  if (errored_ || !script_data_->on_deselect_method()) {
    return;
  }
  InvokeSafe(script_data_->on_deselect_method(), handle_, nullptr, &errored_);
}

bool ScriptInstance::OnSubmit() {
  if (errored_ || !script_data_->on_submit_method()) {
    return false;
  }
  MonoObject* result =
      InvokeSafe(script_data_->on_submit_method(), handle_, nullptr, &errored_);
  if (!result) {
    return false;
  }
  return *(bool*)mono_object_unbox(result);
}

bool ScriptInstance::OnCancel() {
  if (errored_ || !script_data_->on_cancel_method()) {
    return false;
  }
  MonoObject* result =
      InvokeSafe(script_data_->on_cancel_method(), handle_, nullptr, &errored_);
  if (!result) {
    return false;
  }
  return *(bool*)mono_object_unbox(result);
}

void ScriptInstance::OnUIDataChanged(const std::string& variable_name) {
  if (errored_ || !script_data_->on_ui_data_changed_method()) {
    return;
  }
  mono_domain_set(Engine::script_manager().app_domain(), true);
  MonoString* name_str =
      mono_string_new(mono_domain_get(), variable_name.c_str());
  void* args[1];
  args[0] = name_str;
  InvokeSafe(script_data_->on_ui_data_changed_method(), handle_, args,
             &errored_);
}

void ScriptInstance::OnUIEvent(const std::string& event_name) {
  if (errored_ || !script_data_->on_ui_event_method()) {
    return;
  }
  mono_domain_set(Engine::script_manager().app_domain(), true);
  MonoString* name_str = mono_string_new(mono_domain_get(), event_name.c_str());
  void* args[1];
  args[0] = name_str;
  InvokeSafe(script_data_->on_ui_event_method(), handle_, args, &errored_);
}

void ScriptInstance::OnClientConnected(uint64_t session_id) {
  if (errored_ || !script_data_->on_client_connected_method()) {
    return;
  }
  mono_domain_set(Engine::script_manager().app_domain(), true);
  void* args[1];
  args[0] = &session_id;
  InvokeSafe(script_data_->on_client_connected_method(), handle_, args,
             &errored_);
}

void ScriptInstance::OnMatchmaking(const MatchmakingEvent& update) {
  if (errored_ || !script_data_->on_matchmaking_method()) {
    return;
  }
  mono_domain_set(Engine::script_manager().app_domain(), true);
  int type = static_cast<int>(update.type);
  MonoBoolean final = update.final;
  MonoBoolean resumed = update.resumed;
  MonoBoolean relayed = update.path == PeerPath::kRelayed;
  auto text = [](const std::string& s) {
    return mono_string_new(mono_domain_get(), s.c_str());
  };
  void* args[] = {&type,  text(update.peer), text(update.reason),
                  text(update.request), &final, &resumed, &relayed};
  // builds the event in C# and calls OnMatchmaking with it
  InvokeSafe(Engine::script_manager().dispatch_matchmaking_method(), handle_,
             args, &errored_);
}

void ScriptInstance::OnFileDropped(FileDroppedEvent& event) {
  if (errored_ || !script_data_->on_file_dropped_method()) {
    return;
  }
  const std::string* content = event.Read();
  if (content == nullptr) {
    return;
  }
  mono_domain_set(Engine::script_manager().app_domain(), true);
  MonoArray* bytes = mono_array_new(mono_domain_get(), mono_get_byte_class(),
                                    content->size());
  if (!content->empty()) {
    std::memcpy(mono_array_addr(bytes, uint8_t, 0), content->data(),
                content->size());
  }
  void* args[] = {mono_string_new(mono_domain_get(), event.GetName().c_str()),
                  bytes};
  InvokeSafe(script_data_->on_file_dropped_method(), handle_, args, &errored_);
}

void ScriptInstance::OnApplicationPause(bool paused) {
  if (errored_ || !script_data_->on_application_pause_method()) {
    return;
  }
  mono_domain_set(Engine::script_manager().app_domain(), true);
  mono_bool value = paused;
  void* args[] = {&value};
  InvokeSafe(script_data_->on_application_pause_method(), handle_, args,
             &errored_);
}

void ScriptInstance::OnClientDisconnected(uint64_t session_id) {
  if (errored_ || !script_data_->on_client_disconnected_method()) {
    return;
  }
  mono_domain_set(Engine::script_manager().app_domain(), true);
  void* args[1];
  args[0] = &session_id;
  InvokeSafe(script_data_->on_client_disconnected_method(), handle_, args,
             &errored_);
}

void ScriptInstance::OnConnectedToServer() {
  if (errored_ || !script_data_->on_connected_to_server_method()) {
    return;
  }
  mono_domain_set(Engine::script_manager().app_domain(), true);
  InvokeSafe(script_data_->on_connected_to_server_method(), handle_, nullptr,
             &errored_);
}

void ScriptInstance::OnDisconnectedFromServer() {
  if (errored_ || !script_data_->on_disconnected_from_server_method()) {
    return;
  }
  mono_domain_set(Engine::script_manager().app_domain(), true);
  InvokeSafe(script_data_->on_disconnected_from_server_method(), handle_,
             nullptr, &errored_);
}

void ScriptInstance::OnSyncVarChanged(const std::string& var_name) {
  if (errored_ || !script_data_->on_sync_var_changed_method()) {
    return;
  }
  mono_domain_set(Engine::script_manager().app_domain(), true);
  MonoString* name_str = mono_string_new(mono_domain_get(), var_name.c_str());
  void* args[1];
  args[0] = name_str;
  InvokeSafe(script_data_->on_sync_var_changed_method(), handle_, args,
             &errored_);
}

// explicitly instantiate needed types, this is required:
template void ScriptInstance::AttachExternComponent<TransformComponent>(
    std::string, entt::entity);

template <class T>
void ScriptInstance::AttachExternComponent(std::string variable,
                                           entt::entity entity) {
  Scene* scene = behavior_->scene();
  attached_variables_.insert(std::pair(variable, [scene, entity]() {
    return Engine::script_manager().GetComponent<T>(scene, entity);
  }));

  if (has_started_) {
    UpdateAttachments();
  }
}

void ScriptInstance::UpdateAttachments() {
  for (const auto& item : attached_variables_) {
    MonoObject* object = item.second();
    if (!object) {
      continue;
    }
    MonoClassField* field = mono_class_get_field_from_name(
        script_data_->mono_class(), item.first.c_str());
    if (!field) {
      continue;
    }
    mono_field_set_value(handle_, field, object);
  }
}

ScriptManager::~ScriptManager() {
  Destroy();
}

MonoObject* ScriptManager::CreateCSharpEntity(Scene* scene,
                                              entt::entity entity) {
  if (!entity_class_) {
    return nullptr;
  }
  MonoObject* obj = mono_object_new(app_domain_, entity_class_);
  MonoMethod* ctor = mono_class_get_method_from_name(entity_class_, ".ctor", 2);
  if (!ctor) {
    return nullptr;
  }
  uint64_t scene_ptr = reinterpret_cast<uint64_t>(scene);
  uint64_t entity_id = static_cast<uint64_t>(entity);
  void* args[2] = {&scene_ptr, &entity_id};
  InvokeSafe(ctor, obj, args);
  return obj;
}

static MonoObject* CreateComponentWrapper(MonoClass* klass, Scene* scene,
                                          entt::entity entity);

MonoObject* ScriptManager::GetComponentByName(Scene* scene, entt::entity entity,
                                              const std::string& name) {
  if (!scene || entity == entt::null) {
    return nullptr;
  }
  // Check registered engine components first
  auto component = script_components_.find(name);
  if (component != script_components_.end()) {
    Entity owner{entity, scene};
    if (!component->second.type->has(owner)) {
      return nullptr;
    }
    return CreateComponentWrapper(this->*component->second.wrapper_class, scene,
                                  entity);
  }

  // Fall back to checking MonoBehavior scripts by class name
  if (scene->HasComponent<BehaviorsComponent>(entity)) {
    auto& bc = scene->GetComponent<BehaviorsComponent>(entity);
    auto it = bc.behaviors_.find(name);
    if (it != bc.behaviors_.end()) {
      auto* mb = dynamic_cast<MonoBehavior*>(it->second.get());
      if (mb && mb->script_instance()) {
        return mb->script_instance()->handle();
      }
    }
  }

  return nullptr;
}

template <class T>
MonoObject* ScriptManager::GetComponent(wiesel::Scene* scene,
                                        entt::entity entity) {
  auto component = script_components_by_type_.find(entt::type_hash<T>::value());
  if (component == script_components_by_type_.end()) {
    return nullptr;
  }
  return CreateComponentWrapper(this->*component->second.wrapper_class, scene,
                                entity);
}

bool ScriptManager::HasComponentByName(Scene* scene, entt::entity entity,
                                       const std::string& name) {
  auto component = script_components_.find(name);
  if (component != script_components_.end()) {
    Entity owner{entity, scene};
    return component->second.type->has(owner);
  }

  // Check MonoBehavior scripts by class name
  if (scene->HasComponent<BehaviorsComponent>(entity)) {
    auto& bc = scene->GetComponent<BehaviorsComponent>(entity);
    return bc.behaviors_.find(name) != bc.behaviors_.end();
  }

  return false;
}

void ScriptManager::Init(const ScriptManagerProperties&& props) {
  enable_debugger_ = props.enable_debugger;
  LOG_INFO("Initializing mono...");

  std::filesystem::path exe_dir = urkern::GetExecutableDirectory();
  std::filesystem::path mono_dir = exe_dir / "mono";
  if (std::filesystem::exists(mono_dir)) {
    // Without it Mono looks for all but its core library in a GAC. Goes before
    // the MONO_PATH somebody may have set.
    mono_set_assemblies_path((mono_dir / "lib/mono/4.5").string().c_str());
  } else {
    mono_dir = "mono";
  }
  mono_set_dirs((mono_dir / "lib").string().c_str(),
                (mono_dir / "etc").string().c_str());
  mono_config_parse((mono_dir / "etc/mono/config").string().c_str());

  // Set up assembly search paths for automatic DLL resolution
  s_assembly_search_paths.clear();
  s_assembly_search_paths.push_back(exe_dir);
  s_assembly_search_paths.push_back(std::filesystem::current_path());

  LOG_INFO("Assembly search paths:");
  for (const auto& path : s_assembly_search_paths) {
    LOG_INFO("  - {}", path.string());
  }

  mono_install_assembly_preload_hook(AssemblyPreloadHook, nullptr);

  if (enable_debugger_) {
    const char* opt[] = {
        "--debugger-agent=transport=dt_socket,address=127.0.0.1:50000,server=y,"
        "suspend=n"};
    mono_jit_parse_options(1, reinterpret_cast<char**>(&opt));
    mono_debug_init(MONO_DEBUG_FORMAT_MONO);
  }

  // Parts of the class library P/Invoke into a shim called "System.Native",
  // which Mono provides as libmono-native. The mapping normally comes from
  // mono/etc/mono/config, so without it a dev run that has no bundled mono
  // directory loses whole corners of the BCL. The one that bites first is
  // float.ToString, which makes it impossible to print a number.
  //
  // Registered here rather than left to the config file so it holds in both
  // cases.
  std::string native_library = kIsPhone ? "__Internal" : "libmono-native";
  if (std::filesystem::path bundled = mono_dir / "lib/libmono-native.so";
      std::filesystem::exists(bundled)) {
    native_library = bundled.string();
  }
  static const char* const kNativeShims[] = {
      "System.Native",
      "System.Security.Cryptography.Native.OpenSsl",
      "System.Net.Security.Native",
      "System.Globalization.Native",
  };
  for (const char* shim : kNativeShims) {
    mono_dllmap_insert(nullptr, shim, nullptr, native_library.c_str(),
                       nullptr);
  }

  if (Engine::properties().is_exported) {
    if (!std::getenv("MONO_LOG_LEVEL")) {
      mono_trace_set_level_string("info");
      mono_trace_set_mask_string("aot");
    }
    mono_trace_set_log_handler(LogFromMono, nullptr);
    if (std::filesystem::exists(MachineCodePath())) {
      mono_jit_set_aot_mode(MONO_AOT_MODE_HYBRID);
    }
  }
#ifdef WIESEL_PHONE
  // There is no such file on a phone, but the functions are all there.
  mono_dllmap_insert(nullptr, "libc", nullptr, "__Internal", nullptr);
  MonoFunctionsIos();
  mono_icall_table_init();
  WieselRegisterMachineCode();
  mono_jit_set_aot_mode(MONO_AOT_MODE_FULL);
#endif
  root_domain_ = mono_jit_init("WieselJITRuntime");
}

void ScriptManager::Destroy() {
  LOG_INFO("Cleaning up script manager...");
  // mono_domain_set(m_RootDomain, true);
  //mono_domain_unload(m_EngineDomain);
  //mono_domain_free(m_EngineDomain, true);
  //mono_jit_cleanup(m_RootDomain);
}

// --- Helper: collect .cs source files (physical paths for compilation) ---
static std::vector<std::string> CollectCsFiles(const std::string& vfs_prefix) {
  std::vector<std::string> files;
  std::vector<std::string> vfs_files =
      Engine::vfs()->ListFiles(vfs_prefix, true);
  for (const std::string& vfs_path : vfs_files) {
    std::filesystem::path rel(vfs_path);
    if (rel.extension() != ".cs") {
      continue;
    }
    // Compilation needs physical paths
    std::optional<std::filesystem::path> physical =
        Engine::vfs()->GetPhysicalPath(vfs_path);
    if (physical.has_value()) {
      files.push_back(physical->string());
    }
  }
  return files;
}

// The scripts of the app and the generated class they name assets with. Empty
// when it has no scripts.
static std::vector<std::string> CollectAppSources(
    const std::filesystem::path& catalog_dir) {
  std::vector<std::string> sources = CollectCsFiles("app://");
  if (!sources.empty()) {
    sources.push_back(WriteAssetCatalog(catalog_dir).string());
  }
  return sources;
}

// --- Helper: collect DLLs in a directory (excluding a specific one) ---
static std::vector<std::string> CollectLinkLibs(
    const std::filesystem::path& dir, const std::string& exclude_name) {
  std::vector<std::string> libs;
  for (const auto& entry : std::filesystem::directory_iterator(dir)) {
    if (entry.is_regular_file() && entry.path().extension() == ".dll" &&
        entry.path().filename() != exclude_name) {
      libs.push_back(entry.path().string());
    }
  }
  return libs;
}

// Compiles the scripts of the engine into Core.dll and those of the app into
// App.dll, both in `dir`. One without sources stays as it is.
static CompileResult BuildScripts(const std::filesystem::path& dir,
                                  const std::vector<std::string>& core_sources,
                                  const std::vector<std::string>& app_sources,
                                  bool debug) {
  CompileResult result{true, 0, "", ""};
  if (!core_sources.empty()) {
    DCON_LOG_INFO("Compiling core ({} files)...", core_sources.size());
    DotNetProject core("Core");
    core.SetOutputPath((dir / "Core.dll").string());
    core.SetSources(core_sources);
    core.SetGenerateDocs(true);
    result = core.Build(debug);
  }
  if (result.success && !app_sources.empty()) {
    DCON_LOG_INFO("Compiling app ({} files)...", app_sources.size());
    DotNetProject app("App");
    app.SetOutputPath((dir / "App.dll").string());
    app.SetSources(app_sources);
    // Scanned after Core was built, not before. Listing the references up
    // front misses a Core.dll that this call just produced, so the first run
    // of a fresh checkout failed with every engine type unresolved and the
    // second run succeeded.
    app.SetReferences(CollectLinkLibs(dir, "App.dll"));
    result = app.Build(debug);
  }
  return result;
}

// --- Helper: register .cs files as script assets ---
static void RegisterScriptAssets(const std::string& vfs_prefix) {
  std::vector<std::string> files = Engine::vfs()->ListFiles(vfs_prefix, true);
  for (const std::string& vfs_path : files) {
    std::filesystem::path rel_path(vfs_path);
    if (rel_path.extension() == ".cs") {
      std::string name = rel_path.stem().string();
      GameLoader::ImportAsset(name, AssetType::Script, vfs_path);
    }
  }
}

// True when any source is newer than the compiled assembly, or the assembly is
// missing. Without this an edit to an engine script did nothing until someone
// deleted Core.dll by hand, because the compile was skipped whenever the file
// happened to exist.
static bool NeedsRecompile(const std::vector<std::string>& sources,
                           const char* dll_path) {
  std::error_code ec;
  if (!std::filesystem::exists(dll_path, ec)) {
    return true;
  }
  std::filesystem::file_time_type dll_time =
      std::filesystem::last_write_time(dll_path, ec);
  if (ec) {
    return true;
  }

  for (const std::string& source : sources) {
    std::filesystem::file_time_type source_time =
        std::filesystem::last_write_time(source, ec);
    if (ec) {
      continue;
    }
    if (source_time > dll_time) {
      return true;
    }
  }
  return false;
}

// Calls between engine scripts and a program of another version do nothing or
// the wrong thing, without any error.
static void WarnOfOtherEngineScripts() {
  VfsFile file = Engine::vfs()->Open("engine://scripts/Internals.cs");
  if (!file || kBuildInfo.script_api.empty()) {
    return;
  }
  std::string source(reinterpret_cast<const char*>(file.Data()), file.Size());
  std::erase(source, '\r');
  if (Sha256Hex(source) != kBuildInfo.script_api) {
    DCON_LOG_WARN(
        "The engine scripts are not from the build of this program ({}, {} "
        "UTC). Calls into the engine may do nothing, so build it again.",
        kBuildInfo.commit, kBuildInfo.time);
  }
}

void ScriptManager::Reload() {
  PROFILE_ZONE_SCOPED_N("ScriptManager::Reload");
  WarnOfOtherEngineScripts();
  std::vector<std::string> core_sources = CollectCsFiles("engine://scripts");
  if (!core_sources.empty() && !NeedsRecompile(core_sources, kCoreDllPath)) {
    core_sources.clear();
  }
  const std::vector<std::string> app_sources = CollectAppSources("out");
  if (!app_sources.empty()) {
    game_source_ = FindGameSource(Engine::game_info()->compatibility);
  }
  last_compile_result_ =
      BuildScripts(".", core_sources, app_sources, enable_debugger_);
  if (!last_compile_result_.success) {
    DeveloperConsole::Get().LogError("Script compilation failed",
                                     last_compile_result_.output);
    return;
  }

  SwapDomain();
}

void ScriptManager::ReloadAsync(bool force_recompile_core) {
  if (compiling_) {
    return;
  }

  std::vector<std::string> core_sources = CollectCsFiles("engine://scripts");
  std::vector<std::string> app_sources = CollectAppSources("out");
  if (!force_recompile_core && !NeedsRecompile(core_sources, kCoreDllPath)) {
    core_sources.clear();
  }
  if (app_sources.empty() && core_sources.empty()) {
    return;
  }

  WarnOfOtherEngineScripts();
  DCON_LOG_INFO("Compiling scripts (async)...");
  bool debug = enable_debugger_;
  compiling_ = true;

  std::thread([this, core_sources, app_sources, debug,
               compatibility = Engine::game_info()->compatibility]() {
    const GameSource source =
        app_sources.empty() ? game_source_ : FindGameSource(compatibility);
    CompileResult result = BuildScripts(".", core_sources, app_sources, debug);

    Engine::app().SubmitToMainThread([this, result, source]() {
      last_compile_result_ = result;
      compiling_ = false;

      if (!result.success) {
        DeveloperConsole::Get().LogError(
            std::format("Compilation failed (exit code {})",
                        result.exit_code),
            result.output);
        return;
      }

      game_source_ = source;
      SwapDomain();
    });
  }).detach();
}

int ScriptManager::CountGarbageCollections() const {
  int count = 0;
  for (int generation = 0; generation <= mono_gc_max_generation();
       generation++) {
    count += mono_gc_collection_count(generation);
  }
  return count;
}

GameSource ScriptManager::FindGameSource(
    std::span<const std::string> compatibility) {
  const std::optional<std::filesystem::path> assets =
      Engine::vfs()->GetPhysicalPath("app://");
  if (!assets || !std::filesystem::is_directory(*assets)) {
    return {};
  }
  // The folder of the project has them in a folder of their own.
  const std::filesystem::path folder = std::filesystem::canonical(*assets);
  return {.commit = FindGitCommit(folder.parent_path()),
          .compatibility = HashCompatibility(folder, compatibility)};
}

CompileResult ScriptManager::BuildForExport(const std::filesystem::path& dir,
                                            bool with_core) {
  std::vector<std::string> core_sources;
  if (with_core) {
    core_sources = CollectCsFiles("engine://scripts");
  }
  return BuildScripts(dir, core_sources, CollectAppSources(dir), false);
}

void ScriptManager::SwapDomain() {
  PROFILE_ZONE_SCOPED_N("ScriptManager::SwapDomain");
  loaded_ = false;
  UnregisterScriptCommands();

  // Unregister old assets
  AssetManager& mgr = Engine::asset_manager();
  for (AssetHandle handle : mgr.GetAllOfType(AssetType::Script)) {
    mgr.Unregister(handle);
  }

  // Unload old domain
  mono_domain_set(root_domain_, true);
  if (app_domain_ && app_domain_ != root_domain_) {
    PROFILE_ZONE_SCOPED_N("mono_domain_unload");
    mono_domain_unload(app_domain_);
    app_domain_ = nullptr;
  }

  script_data_.clear();
  script_names_.clear();

  RegisterScriptGlue();

  // Load Core.dll (already compiled) - must happen before RegisterComponents
  // because it sets the MonoClass pointers used by RegisterComponent.
  LoadCoreDll();
  RegisterComponents();

  // Register script assets
  RegisterScriptAssets("engine://scripts/");
  RegisterScriptAssets("app://");

  // Load App.dll (already compiled)
  const std::string app_dll = AssemblyPath(kAppDllPath);
  if (std::filesystem::exists(app_dll)) {
    LoadAppDll(app_dll);
  }

  loaded_ = true;
  DCON_LOG_INFO("Scripts loaded ({} scripts)", script_names_.size());
  ScriptsReloadedEvent event{};
  Engine::BroadcastEvent(event);
}

void ScriptManager::LoadCoreDll() {
  PROFILE_ZONE_SCOPED_N("ScriptManager::LoadCoreDll");
  std::string dll_path = AssemblyPath(kCoreDllPath);

  if (!std::filesystem::exists(dll_path)) {
    DCON_LOG_ERROR("Core.dll not found");
    return;
  }

  core_assembly_ = mono_domain_assembly_open(root_domain_, dll_path.c_str());
  if (!core_assembly_) {
    DCON_LOG_ERROR("Failed to load Core.dll assembly from '{}'", dll_path);
    return;
  }

  core_assembly_image_ = mono_assembly_get_image(core_assembly_);
  behavior_class_ = mono_class_from_name(core_assembly_image_, "WieselEngine",
                                         "MonoBehavior");
  set_handle_method_ =
      mono_class_get_method_from_name(behavior_class_, "SetHandle", 1);
  dispatch_matchmaking_method_ = mono_class_get_method_from_name(
      behavior_class_, "DispatchMatchmaking", 7);

  // Component classes
  tag_component_class_ = mono_class_from_name(
      core_assembly_image_, "WieselEngine", "TagComponent");
  transform_component_class_ = mono_class_from_name(
      core_assembly_image_, "WieselEngine", "TransformComponent");
  box_collider_class_ = mono_class_from_name(
      core_assembly_image_, "WieselEngine", "BoxColliderComponent");
  sphere_collider_class_ = mono_class_from_name(
      core_assembly_image_, "WieselEngine", "SphereColliderComponent");
  capsule_collider_class_ = mono_class_from_name(
      core_assembly_image_, "WieselEngine", "CapsuleColliderComponent");
  constraint_class_ = mono_class_from_name(
      core_assembly_image_, "WieselEngine", "ConstraintComponent");
  character_controller_class_ = mono_class_from_name(
      core_assembly_image_, "WieselEngine", "CharacterControllerComponent");
  rigidbody_class_ = mono_class_from_name(core_assembly_image_, "WieselEngine",
                                          "RigidBodyComponent");
  rect_transform_class_ = mono_class_from_name(
      core_assembly_image_, "WieselEngine", "RectTransformComponent");
  canvas_component_class_ = mono_class_from_name(
      core_assembly_image_, "WieselEngine", "CanvasComponent");
  animator_component_class_ = mono_class_from_name(
      core_assembly_image_, "WieselEngine", "AnimatorComponent");
  audio_source_class_ = mono_class_from_name(
      core_assembly_image_, "WieselEngine", "AudioSourceComponent");
  sprite_renderer_class_ = mono_class_from_name(
      core_assembly_image_, "WieselEngine", "SpriteRendererComponent");
  billboard_renderer_class_ = mono_class_from_name(
      core_assembly_image_, "WieselEngine", "BillboardRendererComponent");
  billboard_text_class_ = mono_class_from_name(
      core_assembly_image_, "WieselEngine", "BillboardTextComponent");
  particle_emitter_class_ = mono_class_from_name(
      core_assembly_image_, "WieselEngine", "ParticleEmitterComponent");
  line_renderer_class_ = GetCoreClass("LineRendererComponent");
  fog_volume_class_ = GetCoreClass("FogVolumeComponent");
  bone_attachment_class_ = GetCoreClass("BoneAttachmentComponent");
  mesh_renderer_class_ = GetCoreClass("MeshRendererComponent");
  skinned_mesh_renderer_class_ = GetCoreClass("SkinnedMeshRendererComponent");
  camera_class_ = mono_class_from_name(core_assembly_image_, "WieselEngine",
                                       "CameraComponent");
  light_direct_class_ = mono_class_from_name(
      core_assembly_image_, "WieselEngine", "LightDirectComponent");
  light_point_class_ = mono_class_from_name(
      core_assembly_image_, "WieselEngine", "LightPointComponent");
  ui_document_class_ = mono_class_from_name(
      core_assembly_image_, "WieselEngine", "UIDocumentComponent");
  network_identity_class_ = mono_class_from_name(
      core_assembly_image_, "WieselEngine", "NetworkIdentityComponent");
  vector3f_class_ =
      mono_class_from_name(core_assembly_image_, "WieselEngine", "Vector3f");
  entity_class_ =
      mono_class_from_name(core_assembly_image_, "WieselEngine", "Entity");
  prefab_class_ =
      mono_class_from_name(core_assembly_image_, "WieselEngine", "Prefab");
  audio_clip_class_ =
      mono_class_from_name(core_assembly_image_, "WieselEngine", "AudioClip");
  font_class_ =
      mono_class_from_name(core_assembly_image_, "WieselEngine", "Font");
}

bool ScriptManager::LoadAppDll(const std::string& dll_path) {
  PROFILE_ZONE_SCOPED_N("ScriptManager::LoadAppDll");
  // A domain of its own can be unloaded, to load changed scripts. Mono uses
  // machine code only in the first one, and an exported game never reloads.
  app_domain_ = Engine::properties().is_exported
                    ? root_domain_
                    : mono_domain_create_appdomain(
                          const_cast<char*>("WieselApp"), nullptr);
  // HttpClient and others ask for a config file. It does not have to exist.
  const std::filesystem::path app_dir =
      std::filesystem::absolute(dll_path).parent_path();
  mono_domain_set_config(app_domain_, app_dir.string().c_str(),
                         (app_dir / "App.config").string().c_str());
  mono_domain_set(app_domain_, true);
  LOG_INFO("Loading App.dll from {}", dll_path);
  app_assembly_ = mono_domain_assembly_open(app_domain_, dll_path.c_str());
  if (!app_assembly_) {
    DCON_LOG_ERROR("Failed to load App.dll: {}", dll_path);
    return false;
  }

  app_assembly_image_ = mono_assembly_get_image(app_assembly_);
  // Nothing is left in it to run then, and Mono crashes when it tries.
  if (!kIsPhone &&
      mono_class_from_name(app_assembly_image_, "", "Protected") &&
      (s_machine_code_refused || !std::filesystem::exists(MachineCodePath()))) {
    const std::string message =
        std::format("{} is missing or does not fit this computer. A virus "
                    "scanner may have removed it.",
                    MachineCodePath());
    LOG_ERROR("{}", message);
    if (Engine::window()) {
      SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "The game cannot start",
                               message.c_str(), nullptr);
    }
    Engine::app().Close(1);
    return false;
  }
  // Which table of names belongs to it, see ProtectScripts
  LOG_INFO("App.dll is build {}",
           std::string(mono_image_get_guid(app_assembly_image_)).substr(0, 8));

  const MonoTableInfo* table_info =
      mono_image_get_table_info(app_assembly_image_, MONO_TABLE_TYPEDEF);
  int rows = mono_table_info_get_rows(table_info);

  for (int i = 0; i < rows; i++) {
    uint32_t cols[MONO_TYPEDEF_SIZE];
    mono_metadata_decode_row(table_info, i, cols, MONO_TYPEDEF_SIZE);
    std::string class_name =
        mono_metadata_string_heap(app_assembly_image_, cols[MONO_TYPEDEF_NAME]);
    if (class_name == "<Module>") {
      continue;
    }

    std::string class_namespace = mono_metadata_string_heap(
        app_assembly_image_, cols[MONO_TYPEDEF_NAMESPACE]);
    MonoClass* klass = mono_class_from_name(
        app_assembly_image_, class_namespace.c_str(), class_name.c_str());
    if (!klass) {
      continue;
    }

    // Only register classes that inherit from MonoBehavior
    if (!mono_class_is_subclass_of(klass, behavior_class_, false)) {
      continue;
    }

    std::unordered_map<std::string, FieldData> fields;
    std::vector<std::string> net_var_fields;
    MonoClassField* field;
    void* iter = nullptr;
    while ((field = mono_class_get_fields(klass, &iter))) {
      std::string field_name = mono_field_get_name(field);
      uint32_t field_flags = mono_field_get_flags(field);
      // Mono field access mask: 0x0007 isolates the access level bits.
      // 0x0006 = public. Only expose public fields to the inspector.
      if ((field_flags & 0x0007) != 0x0006) {
        continue;
      }
      fields.insert(
          std::pair(field_name, FieldData(field, field_name, field_flags)));

      // Detect NetworkVariable<T> fields
      MonoType* field_type = mono_field_get_type(field);
      if (mono_type_get_type(field_type) == MONO_TYPE_GENERICINST) {
        MonoClass* field_class = mono_class_from_mono_type(field_type);
        const char* field_class_name = mono_class_get_name(field_class);
        if (field_class_name &&
            std::string_view(field_class_name).starts_with("NetworkVariable")) {
          net_var_fields.push_back(field_name);
          LOG_DEBUG("  Discovered NetworkVariable: {}::{}", class_name,
                    field_name);
        }
      }
    }

    MonoMethod* on_start = mono_class_get_method_from_name(klass, "OnStart", 0);
    MonoMethod* on_update =
        mono_class_get_method_from_name(klass, "OnUpdate", 1);
    MonoMethod* on_key_pressed =
        mono_class_get_method_from_name(klass, "OnKeyPressed", 2);
    MonoMethod* on_key_released =
        mono_class_get_method_from_name(klass, "OnKeyReleased", 1);
    MonoMethod* on_mouse_moved =
        mono_class_get_method_from_name(klass, "OnMouseMoved", 3);
    MonoMethod* on_trigger_enter =
        mono_class_get_method_from_name(klass, "OnTriggerEnter", 1);
    MonoMethod* on_trigger_stay =
        mono_class_get_method_from_name(klass, "OnTriggerStay", 1);
    MonoMethod* on_trigger_exit =
        mono_class_get_method_from_name(klass, "OnTriggerExit", 1);
    MonoMethod* on_collision_enter =
        mono_class_get_method_from_name(klass, "OnCollisionEnter", 1);
    MonoMethod* on_collision_stay =
        mono_class_get_method_from_name(klass, "OnCollisionStay", 1);
    MonoMethod* on_collision_exit =
        mono_class_get_method_from_name(klass, "OnCollisionExit", 1);
    MonoMethod* on_disable =
        mono_class_get_method_from_name(klass, "OnDisable", 0);
    MonoMethod* on_destroy =
        mono_class_get_method_from_name(klass, "OnDestroy", 0);
    MonoMethod* on_ptr_click =
        mono_class_get_method_from_name(klass, "OnPointerClick", 2);
    MonoMethod* on_ptr_down =
        mono_class_get_method_from_name(klass, "OnPointerDown", 2);
    MonoMethod* on_ptr_up =
        mono_class_get_method_from_name(klass, "OnPointerUp", 2);
    MonoMethod* on_ptr_enter =
        mono_class_get_method_from_name(klass, "OnPointerEnter", 0);
    MonoMethod* on_ptr_exit =
        mono_class_get_method_from_name(klass, "OnPointerExit", 0);
    MonoMethod* on_select =
        mono_class_get_method_from_name(klass, "OnSelect", 0);
    MonoMethod* on_deselect =
        mono_class_get_method_from_name(klass, "OnDeselect", 0);
    MonoMethod* on_submit =
        mono_class_get_method_from_name(klass, "OnSubmit", 0);
    MonoMethod* on_cancel =
        mono_class_get_method_from_name(klass, "OnCancel", 0);
    MonoMethod* on_ui_data_changed =
        mono_class_get_method_from_name(klass, "OnUIDataChanged", 1);
    MonoMethod* on_ui_event =
        mono_class_get_method_from_name(klass, "OnUIEvent", 1);

    auto script_data = std::make_shared<ScriptData>(
        klass, on_start, on_update, set_handle_method_, on_key_pressed,
        on_key_released, on_mouse_moved, on_trigger_enter, on_trigger_stay,
        on_trigger_exit, on_collision_enter, on_collision_stay,
        on_collision_exit, on_disable, on_destroy, on_ptr_click,
        on_ptr_down, on_ptr_up, on_ptr_enter, on_ptr_exit, on_select,
        on_deselect, on_submit, on_cancel, on_ui_data_changed, on_ui_event,
        fields);

    // Store discovered NetworkVariable field names
    script_data->network_var_fields_ = std::move(net_var_fields);

    // The contact-carrying OnCollisionEnter overload. Distinguished from the
    // one-argument version by arity, which is how methods are resolved here.
    script_data->on_late_update_method_ =
        mono_class_get_method_from_name(klass, "OnLateUpdate", 1);
    script_data->on_collision_enter_contact_method_ =
        mono_class_get_method_from_name(klass, "OnCollisionEnter", 4);

    // Discover network callback methods
    script_data->on_client_connected_method_ =
        mono_class_get_method_from_name(klass, "OnClientConnected", 1);
    script_data->on_matchmaking_method_ =
        mono_class_get_method_from_name(klass, "OnMatchmaking", 1);
    script_data->on_file_dropped_method_ =
        mono_class_get_method_from_name(klass, "OnFileDropped", 2);
    script_data->on_application_pause_method_ =
        mono_class_get_method_from_name(klass, "OnApplicationPause", 1);
    script_data->on_client_disconnected_method_ =
        mono_class_get_method_from_name(klass, "OnClientDisconnected", 1);
    script_data->on_connected_to_server_method_ =
        mono_class_get_method_from_name(klass, "OnConnectedToServer", 0);
    script_data->on_disconnected_from_server_method_ =
        mono_class_get_method_from_name(klass, "OnDisconnectedFromServer", 0);
    script_data->on_sync_var_changed_method_ =
        mono_class_get_method_from_name(klass, "OnSyncVarChanged", 1);

    // Discover RPC methods ([ServerRpc] and [ClientRpc] attributes)
    {
      // The attributes live in Core, not in the game assembly that uses them.
      // Looking them up in the app image returns null, and a null attribute
      // class matches nothing, so every RPC went undiscovered and every call
      // to one silently did nothing.
      MonoClass* server_rpc_attr = mono_class_from_name(
          core_assembly_image_, "WieselEngine", "ServerRpcAttribute");
      MonoClass* client_rpc_attr = mono_class_from_name(
          core_assembly_image_, "WieselEngine", "ClientRpcAttribute");
      if (!server_rpc_attr || !client_rpc_attr) {
        LOG_ERROR("RPC attributes not found in Core; RPCs will not work");
      }

      void* method_iter = nullptr;
      MonoMethod* method;
      while ((method = mono_class_get_methods(klass, &method_iter))) {
        const char* method_name = mono_method_get_name(method);
        if (!method_name) {
          continue;
        }

        MonoCustomAttrInfo* attrs = mono_custom_attrs_from_method(method);
        if (!attrs) {
          continue;
        }

        bool is_server = server_rpc_attr &&
            mono_custom_attrs_has_attr(attrs, server_rpc_attr);
        bool is_client = client_rpc_attr &&
            mono_custom_attrs_has_attr(attrs, client_rpc_attr);
        mono_custom_attrs_free(attrs);

        if (!is_server && !is_client) {
          continue;
        }

        std::string rpc_name(method_name);
        ScriptData::RpcMethodInfo info;
        info.method = method;
        info.rpc_name = rpc_name;
        info.is_server_rpc = is_server;

        // Discover parameter types for auto-serialization
        MonoMethodSignature* sig = mono_method_signature(method);
        uint32_t param_count = mono_signature_get_param_count(sig);
        void* param_iter = nullptr;
        MonoType* param_type;
        while ((param_type = mono_signature_get_params(sig, &param_iter))) {
          info.param_mono_types.push_back(mono_type_get_type(param_type));
        }

        script_data->rpc_methods()[rpc_name] = info;
        LOG_DEBUG("  Discovered RPC: {}::{} ({} params, {})",
                  class_name, rpc_name, param_count,
                  is_server ? "ServerRpc" : "ClientRpc");
      }
    }

    script_data_.insert(std::pair(class_name, script_data));
    script_names_.push_back(class_name);
    LOG_INFO("Registered script: {}", class_name);
  }
  return true;
}

// Helper: create a C# component wrapper by calling its (Entity) constructor.
static MonoObject* CreateComponentWrapper(MonoClass* klass, Scene* scene,
                                          entt::entity entity) {
  MonoObject* obj =
      mono_object_new(Engine::script_manager().app_domain(), klass);
  MonoObject* entity_obj =
      Engine::script_manager().CreateCSharpEntity(scene, entity);
  void* args[1] = {entity_obj};
  MonoMethod* method = mono_class_get_method_from_name(klass, ".ctor", 1);
  InvokeSafe(method, obj, args);
  return obj;
}

void ScriptManager::RegisterComponents() {
  PROFILE_ZONE_SCOPED_N("ScriptManager::RegisterComponents");
  script_components_.clear();
  script_components_by_type_.clear();

  RegisterComponent<TagComponent>("TagComponent",
                                  &ScriptManager::tag_component_class_);

  RegisterComponent<TransformComponent>(
      "TransformComponent", &ScriptManager::transform_component_class_);

  RegisterComponent<BoxColliderComponent>("BoxColliderComponent",
                                          &ScriptManager::box_collider_class_);

  RegisterComponent<SphereColliderComponent>(
      "SphereColliderComponent", &ScriptManager::sphere_collider_class_);

  RegisterComponent<CapsuleColliderComponent>(
      "CapsuleColliderComponent", &ScriptManager::capsule_collider_class_);

  RegisterComponent<CharacterControllerComponent>(
      "CharacterControllerComponent",
      &ScriptManager::character_controller_class_);

  RegisterComponent<ConstraintComponent>("ConstraintComponent",
                                         &ScriptManager::constraint_class_);

  RegisterComponent<RigidBodyComponent>("RigidBodyComponent",
                                        &ScriptManager::rigidbody_class_);

  RegisterComponent<RectangleTransformComponent>(
      "RectTransformComponent", &ScriptManager::rect_transform_class_);

  RegisterComponent<CanvasComponent>("CanvasComponent",
                                     &ScriptManager::canvas_component_class_);

  if (animator_component_class_) {
    RegisterComponent<AnimatorComponent>(
        "AnimatorComponent", &ScriptManager::animator_component_class_);
  }

  if (bone_attachment_class_) {
    RegisterComponent<BoneAttachmentComponent>(
        "BoneAttachmentComponent", &ScriptManager::bone_attachment_class_);
  }

  if (audio_source_class_) {
    RegisterComponent<AudioSourceComponent>(
        "AudioSourceComponent", &ScriptManager::audio_source_class_);
  }

  if (camera_class_) {
    RegisterComponent<CameraComponent>("CameraComponent",
                                       &ScriptManager::camera_class_);
  }

  if (light_direct_class_) {
    RegisterComponent<LightDirectComponent>(
        "LightDirectComponent", &ScriptManager::light_direct_class_);
  }

  if (light_point_class_) {
    RegisterComponent<LightPointComponent>("LightPointComponent",
                                           &ScriptManager::light_point_class_);
  }

  if (sprite_renderer_class_) {
    RegisterComponent<SpriteRendererComponent>(
        "SpriteRendererComponent", &ScriptManager::sprite_renderer_class_);
  }

  if (billboard_renderer_class_) {
    RegisterComponent<BillboardRendererComponent>(
        "BillboardRendererComponent",
        &ScriptManager::billboard_renderer_class_);
  }

  if (line_renderer_class_) {
    RegisterComponent<LineRendererComponent>(
        "LineRendererComponent", &ScriptManager::line_renderer_class_);
  }

  if (fog_volume_class_) {
    RegisterComponent<FogVolumeComponent>("FogVolumeComponent",
                                          &ScriptManager::fog_volume_class_);
  }

  if (mesh_renderer_class_) {
    RegisterComponent<MeshRendererComponent>(
        "MeshRendererComponent", &ScriptManager::mesh_renderer_class_);
  }

  if (skinned_mesh_renderer_class_) {
    RegisterComponent<SkinnedMeshRendererComponent>(
        "SkinnedMeshRendererComponent",
        &ScriptManager::skinned_mesh_renderer_class_);
  }

  if (particle_emitter_class_) {
    RegisterComponent<ParticleEmitterComponent>(
        "ParticleEmitterComponent", &ScriptManager::particle_emitter_class_);
  }

  if (billboard_text_class_) {
    RegisterComponent<BillboardTextComponent>(
        "BillboardTextComponent", &ScriptManager::billboard_text_class_);
  }

  if (ui_document_class_) {
    RegisterComponent<UIDocumentComponent>("UIDocumentComponent",
                                           &ScriptManager::ui_document_class_);
  }

  if (network_identity_class_) {
    RegisterComponent<NetworkIdentityComponent>(
        "NetworkIdentityComponent", &ScriptManager::network_identity_class_);
  }
}

std::unique_ptr<ScriptInstance> ScriptManager::CreateScriptInstance(
    MonoBehavior* behavior) {
  if (!script_data_.contains(behavior->GetName())) {
    return nullptr;
  }
  std::shared_ptr<ScriptData> data = script_data_[behavior->GetName()];
  return std::make_unique<ScriptInstance>(data, behavior);
}

MonoClass* ScriptManager::GetCoreClass(const char* name) const {
  if (!core_assembly_image_) {
    return nullptr;
  }
  return mono_class_from_name(core_assembly_image_, "WieselEngine", name);
}

template <class T>
void ScriptManager::RegisterComponent(
    std::string name, MonoClass* ScriptManager::* wrapper_class) {
  const ComponentType* type = ComponentRegistry::Find<T>();
  if (!type) {
    LOG_ERROR("Script component {} is not in the component registry", name);
    return;
  }
  ScriptComponent component{type, wrapper_class};
  script_components_.insert(std::pair(std::move(name), component));
  script_components_by_type_.insert(std::pair(type->type_id, component));
}

void ScriptManager::AddComponentByName(Scene* scene, entt::entity entity,
                                       const std::string& name) {
  auto it = script_components_.find(name);
  if (it == script_components_.end()) {
    return;
  }
  Entity owner{entity, scene};
  if (!it->second.type->has(owner)) {
    it->second.type->add(owner);
  }
}

void ScriptManager::RemoveComponentByName(Scene* scene, entt::entity entity,
                                          const std::string& name) {
  auto it = script_components_.find(name);
  if (it == script_components_.end() || it->second.type->always_present) {
    return;
  }
  Entity owner{entity, scene};
  it->second.type->remove(owner);
}
}  // namespace wiesel