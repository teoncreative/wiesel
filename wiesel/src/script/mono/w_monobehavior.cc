//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "script/mono/w_monobehavior.h"

#include "debug/w_profile_scope.h"
#include "events/w_appevents.h"
#include "events/w_network_events.h"
#include "input/w_input.h"
#include "networking/w_replication_types.h"
#include "mono_wrappers.h"
#include "script/w_script_field_registry.h"
#include "script/w_scriptmanager.h"
#include "w_engine.h"

namespace wiesel {

MonoBehavior::MonoBehavior(Entity entity, const std::string& script_name)
    : IBehavior(script_name, entity) {
  script_instance_ = nullptr;
  InstantiateScript();
}

MonoBehavior::~MonoBehavior() {}

void MonoBehavior::OnUpdate(float_t delta_time) {
  if (unset_ || !enabled_) {
    return;
  }
  ProfileScope zone(name_);
  script_instance_->OnUpdate(delta_time);
}

bool MonoBehavior::OnLateUpdate(float_t delta_time) {
  if (unset_ || !enabled_) {
    return false;
  }
  ProfileScope zone(name_);
  return script_instance_->OnLateUpdate(delta_time);
}

bool MonoBehavior::HasStarted() const {
  return script_instance_ && script_instance_->has_started();
}

void MonoBehavior::OnDestroy() {
  script_instance_->OnDestroy();
  // Nothing calls it any more.
  unset_ = true;
}

void MonoBehavior::SetEnabled(bool enabled) {
  const bool was_enabled = std::exchange(enabled_, enabled);
  if (was_enabled && !enabled && HasStarted()) {
    script_instance_->OnDisable();
  }
}

void MonoBehavior::OnEvent(Event& event) {
  EventDispatcher dispatcher{event};

  dispatcher.Dispatch<ScriptsReloadedEvent>(WIESEL_BIND_FN(OnReloadScripts));
  dispatcher.Dispatch<KeyPressedEvent>(WIESEL_BIND_FN(OnKeyPressed));
  dispatcher.Dispatch<KeyReleasedEvent>(WIESEL_BIND_FN(OnKeyReleased));
  dispatcher.Dispatch<MouseMovedEvent>(WIESEL_BIND_FN(OnMouseMoved));
  dispatcher.Dispatch<NetworkClientConnectedEvent>(
      WIESEL_BIND_FN(OnNetworkClientConnected));
  dispatcher.Dispatch<MatchmakingUpdateEvent>(
      WIESEL_BIND_FN(OnMatchmakingUpdate));
  dispatcher.Dispatch<FileDroppedEvent>(WIESEL_BIND_FN(OnFileDropped));
  dispatcher.Dispatch<BackgroundEvent>(WIESEL_BIND_FN(OnBackground));
  dispatcher.Dispatch<NetworkClientDisconnectedEvent>(
      WIESEL_BIND_FN(OnNetworkClientDisconnected));
  dispatcher.Dispatch<NetworkConnectedToServerEvent>(
      WIESEL_BIND_FN(OnNetworkConnectedToServer));
  dispatcher.Dispatch<NetworkDisconnectedFromServerEvent>(
      WIESEL_BIND_FN(OnNetworkDisconnectedFromServer));
}

void MonoBehavior::InstantiateScript() {
  if (name_.empty()) {
    return;
  }
  script_instance_ = Engine::script_manager().CreateScriptInstance(this);
  if (script_instance_) {
    unset_ = false;
    enabled_ = true;
    ApplyPendingFields();
  }
}

void MonoBehavior::SetPendingFields(nlohmann::json fields) {
  pending_fields_ = std::move(fields);
  if (script_instance_) {
    ApplyPendingFields();
  }
}

void MonoBehavior::ApplyPendingFields() {
  if (pending_fields_.empty() || !script_instance_) {
    return;
  }
  for (auto& [field_name, field_data] :
       script_instance_->script_data().fields()) {
    if (!pending_fields_.contains(field_name)) {
      continue;
    }
    std::string type_name =
        mono_type_get_name(mono_field_get_type(field_data.field()));
    ScriptFieldTypeRegistry::DeserializeField(
        type_name, script_instance_->handle(), field_data.field(),
        pending_fields_[field_name], scene_);
  }
  pending_fields_.clear();
}

bool MonoBehavior::OnReloadScripts(ScriptsReloadedEvent& event) {
  std::map<std::string, std::function<MonoObject*()>> copy;
  if (script_instance_) {
    copy = script_instance_->attached_variables_;
    // Detach before destroying so the destructor doesn't touch the dead domain
    script_instance_->Detach();
  }
  script_instance_ = nullptr;
  InstantiateScript();
  if (script_instance_) {
    script_instance_->attached_variables_ = copy;
  } else {
    // its class is gone, or did not compile
    unset_ = true;
  }
  return false;
}

bool MonoBehavior::OnKeyPressed(KeyPressedEvent& event) {
  if (unset_ || !enabled_) {
    return false;
  }
  return script_instance_->OnKeyPressed(event);
}

bool MonoBehavior::OnKeyReleased(KeyReleasedEvent& event) {
  if (unset_ || !enabled_) {
    return false;
  }
  return script_instance_->OnKeyReleased(event);
}

bool MonoBehavior::OnMouseMoved(MouseMovedEvent& event) {
  if (unset_ || !enabled_) {
    return false;
  }
  return script_instance_->OnMouseMoved(event);
}

bool MonoBehavior::OnNetworkClientConnected(
    NetworkClientConnectedEvent& event) {
  if (unset_ || !enabled_) {
    return false;
  }
  script_instance_->OnClientConnected(event.session_id());
  return false;
}

bool MonoBehavior::OnMatchmakingUpdate(MatchmakingUpdateEvent& event) {
  if (unset_ || !enabled_) {
    return false;
  }
  script_instance_->OnMatchmaking(event.update());
  return false;
}

bool MonoBehavior::OnFileDropped(FileDroppedEvent& event) {
  if (unset_ || !enabled_) {
    return false;
  }
  script_instance_->OnFileDropped(event);
  return false;
}

bool MonoBehavior::OnBackground(BackgroundEvent& event) {
  if (unset_ || !enabled_) {
    return false;
  }
  script_instance_->OnApplicationPause(event.entered());
  return false;
}

bool MonoBehavior::OnNetworkClientDisconnected(
    NetworkClientDisconnectedEvent& event) {
  if (unset_ || !enabled_) {
    return false;
  }
  script_instance_->OnClientDisconnected(event.session_id());
  return false;
}

bool MonoBehavior::OnNetworkConnectedToServer(
    NetworkConnectedToServerEvent& event) {
  if (unset_ || !enabled_) {
    return false;
  }
  script_instance_->OnConnectedToServer();
  return false;
}

bool MonoBehavior::OnNetworkDisconnectedFromServer(
    NetworkDisconnectedFromServerEvent& event) {
  if (unset_ || !enabled_) {
    return false;
  }
  script_instance_->OnDisconnectedFromServer();
  return false;
}

bool MonoBehavior::OnPointerClick(float x, float y) {
  if (script_instance_) {
    return script_instance_->OnPointerClick(x, y);
  }
  return false;
}

bool MonoBehavior::OnPointerDown(float x, float y) {
  if (script_instance_) {
    return script_instance_->OnPointerDown(x, y);
  }
  return false;
}

bool MonoBehavior::OnPointerUp(float x, float y) {
  if (script_instance_) {
    return script_instance_->OnPointerUp(x, y);
  }
  return false;
}

void MonoBehavior::OnPointerEnter() {
  if (script_instance_) {
    script_instance_->OnPointerEnter();
  }
}

void MonoBehavior::OnPointerExit() {
  if (script_instance_) {
    script_instance_->OnPointerExit();
  }
}

void MonoBehavior::OnSelect() {
  if (script_instance_) {
    script_instance_->OnSelect();
  }
}

void MonoBehavior::OnDeselect() {
  if (script_instance_) {
    script_instance_->OnDeselect();
  }
}

bool MonoBehavior::OnSubmit() {
  if (script_instance_) {
    return script_instance_->OnSubmit();
  }
  return false;
}

bool MonoBehavior::OnCancel() {
  if (script_instance_) {
    return script_instance_->OnCancel();
  }
  return false;
}

static void InvokeRpcMethod(ScriptInstance* instance,
                            const ScriptData::RpcMethodInfo& info,
                            const std::string& args_json, Scene* scene) {
  auto& fields = instance->script_data().fields();
  (void)fields;

  MonoMethodSignature* sig = mono_method_signature(info.method);
  uint32_t param_count = mono_signature_get_param_count(sig);

  nlohmann::json args_arr;
  if (!args_json.empty()) {
    args_arr = nlohmann::json::parse(args_json, nullptr, false);
  }
  if (!args_arr.is_array()) {
    args_arr = nlohmann::json::array();
  }

  std::vector<void*> invoke_args(param_count, nullptr);
  std::vector<MonoObject*> boxed_values(param_count, nullptr);
  std::vector<std::string> param_type_names(param_count);

  void* param_iter = nullptr;
  for (uint32_t i = 0; i < param_count; i++) {
    MonoType* param_type = mono_signature_get_params(sig, &param_iter);
    param_type_names[i] = mono_type_get_name(param_type);

    if (i >= args_arr.size()) {
      continue;
    }
    const auto& arg_entry = args_arr[i];
    nlohmann::json val = arg_entry.is_object() && arg_entry.contains("value")
                             ? arg_entry["value"]
                             : arg_entry;

    MonoObject* boxed = ScriptFieldTypeRegistry::DeserializeValue(
        param_type_names[i], val, scene);
    boxed_values[i] = boxed;

    // For value types, unbox and pass the raw pointer.
    // For reference types, pass the MonoObject* directly.
    int mono_type_kind = mono_type_get_type(param_type);
    bool is_value_type =
        mono_type_kind != MONO_TYPE_STRING &&
        mono_type_kind != MONO_TYPE_CLASS &&
        mono_type_kind != MONO_TYPE_OBJECT &&
        mono_type_kind != MONO_TYPE_SZARRAY &&
        mono_type_kind != MONO_TYPE_ARRAY;
    if (boxed && is_value_type) {
      invoke_args[i] = mono_object_unbox(boxed);
    } else {
      invoke_args[i] = boxed;
    }
  }

  bool errored = false;
  InvokeSafe(info.method, instance->handle(), invoke_args.data(), &errored);
}

void MonoBehavior::OnServerRpc(const std::string& rpc_name,
                               const std::string& args_json) {
  if (!script_instance_) return;
  auto& rpcs = script_instance_->script_data().rpc_methods();
  auto it = rpcs.find(rpc_name);
  if (it == rpcs.end() || !it->second.is_server_rpc) return;
  InvokeRpcMethod(script_instance_.get(), it->second, args_json, scene_);
}

void MonoBehavior::OnClientRpc(const std::string& rpc_name,
                               const std::string& args_json) {
  if (!script_instance_) return;
  auto& rpcs = script_instance_->script_data().rpc_methods();
  auto it = rpcs.find(rpc_name);
  if (it == rpcs.end() || it->second.is_server_rpc) return;
  InvokeRpcMethod(script_instance_.get(), it->second, args_json, scene_);
}

// Physics callbacks forward straight through to the script instance, which
// resolves the matching C# method. A behavior with no script instance, or a
// script that never overrode the method, costs a null check.
void MonoBehavior::OnCollisionEnter(Entity other) {
  if (script_instance_) {
    script_instance_->OnCollisionEnter(other.handle());
  }
}

void MonoBehavior::OnCollisionStay(Entity other) {
  if (script_instance_) {
    script_instance_->OnCollisionStay(other.handle());
  }
}

void MonoBehavior::OnCollisionExit(Entity other) {
  if (script_instance_) {
    script_instance_->OnCollisionExit(other.handle());
  }
}

void MonoBehavior::OnCollisionEnterContact(Entity other,
                                           const glm::vec3& point,
                                           const glm::vec3& normal,
                                           float impulse) {
  if (script_instance_) {
    script_instance_->OnCollisionEnterContact(other.handle(), point, normal,
                                              impulse);
  }
}

void MonoBehavior::OnTriggerEnter(Entity other) {
  if (script_instance_) {
    script_instance_->OnTriggerEnter(other.handle());
  }
}

void MonoBehavior::OnTriggerStay(Entity other) {
  if (script_instance_) {
    script_instance_->OnTriggerStay(other.handle());
  }
}

void MonoBehavior::OnTriggerExit(Entity other) {
  if (script_instance_) {
    script_instance_->OnTriggerExit(other.handle());
  }
}

void MonoBehavior::OnSyncVarChanged(const std::string& var_name) {
  if (!script_instance_) {
    return;
  }

  auto& fields = script_instance_->script_data().fields();
  auto it = fields.find(var_name);
  if (it == fields.end() || !it->second.is_network_var()) {
    return;
  }

  MonoObject* net_var = nullptr;
  mono_field_get_value(script_instance_->handle(), it->second.field(),
                       &net_var);
  if (!net_var) {
    return;
  }

  if (!scene_ || !scene_->HasComponent<NetworkIdentityComponent>(handle())) {
    return;
  }
  auto& net_id = scene_->GetComponent<NetworkIdentityComponent>(handle());
  auto var_it = net_id.sync_vars.find(var_name);
  if (var_it == net_id.sync_vars.end()) {
    return;
  }

  MonoClass* net_var_class = mono_object_get_class(net_var);
  MonoClassField* val_field =
      mono_class_get_field_from_name(net_var_class, "value");
  if (!val_field) {
    return;
  }

  ScriptFieldTypeRegistry::DeserializeField(
      it->second.inner_type_name(), net_var, val_field, var_it->second,
      scene_);

  script_instance_->OnSyncVarChanged(var_name);
}

}  // namespace wiesel