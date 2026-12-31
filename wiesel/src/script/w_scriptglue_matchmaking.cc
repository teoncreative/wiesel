//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include <mono/jit/jit.h>
#include <mono/metadata/appdomain.h>
#include <mono/metadata/object.h>

#include <charconv>
#include <locale>
#include <sstream>

#include "game/w_game_info.h"
#include "networking/w_matchmaking_manager.h"
#include "script/mono/w_mono_util.h"
#include "script/w_scriptglue.h"
#include "script/w_scriptmanager.h"
#include "util/w_logger.h"
#include "w_engine.h"

// The native side of Matchmaking.cs. Lobbies, matches and attributes cross over
// as lists of texts, which both sides read in the same order.
namespace wiesel {

namespace {

MonoString* ToMono(const std::string& text) {
  return mono_string_new(Engine::script_manager().app_domain(), text.c_str());
}

MonoArray* ToMono(const std::vector<std::string>& texts) {
  MonoArray* out = mono_array_new(Engine::script_manager().app_domain(),
                                  mono_get_string_class(), texts.size());
  for (size_t i = 0; i < texts.size(); i++) {
    mono_array_setref(out, i, ToMono(texts[i]));
  }
  return out;
}

std::span<const uint8_t> ToSpan(MonoArray* bytes) {
  if (bytes == nullptr || mono_array_length(bytes) == 0) {
    return {};
  }
  return {mono_array_addr(bytes, uint8_t, 0), mono_array_length(bytes)};
}

MatchAttributes UnpackAttributes(MonoArray* packed) {
  MatchAttributes out;
  size_t count = packed != nullptr ? mono_array_length(packed) : 0;
  auto text = [packed](size_t i) {
    return ToString(mono_array_get(packed, MonoString*, i));
  };
  for (size_t i = 0; i + 2 < count; i += 3) {
    std::string type = text(i + 1);
    std::string value = text(i + 2);
    if (type == "b") {
      out[text(i)] = value == "1";
    } else if (type == "s") {
      out[text(i)] = value;
    } else {
      // Not std::from_chars, which only reads whole numbers before iOS 26
      double number = 0;
      std::istringstream stream(value);
      stream.imbue(std::locale::classic());
      stream >> number;
      out[text(i)] = number;
    }
  }
  return out;
}

void PackAttributes(const MatchAttributes& attributes,
                    std::vector<std::string>& out) {
  for (const auto& [name, value] : attributes) {
    out.push_back(name);
    if (const bool* flag = std::get_if<bool>(&value)) {
      out.insert(out.end(), {"b", *flag ? "1" : "0"});
    } else if (const double* number = std::get_if<double>(&value)) {
      // not std::to_string, which rounds and minds the locale
      char text[32];
      char* end = std::to_chars(text, text + sizeof(text), *number).ptr;
      out.insert(out.end(), {"n", std::string(text, end)});
    } else {
      out.insert(out.end(), {"s", std::get<std::string>(value)});
    }
  }
}

void PackPlayers(const std::vector<MatchPlayer>& players,
                 std::vector<std::string>& out) {
  out.push_back(std::to_string(players.size()));
  for (const MatchPlayer& player : players) {
    out.insert(out.end(),
               {player.id, std::to_string(player.team), player.data});
  }
}

NetworkSendOptions ToOptions(bool reliable, bool ordered, int channel) {
  return {.reliable = reliable,
          .ordered = ordered,
          .channel = static_cast<uint8_t>(channel)};
}

// Only players with the same one meet.
std::string BuildName() {
  const std::shared_ptr<GameInfo> info = Engine::game_info();
  if (info == nullptr) {
    return "";
  }
  const std::string& compatibility = Engine::game_source().compatibility;
  return compatibility.empty() ? info->version
                               : info->version + "-" + compatibility;
}

void Internals_Matchmaking_Connect(MonoString* endpoint, MonoString* game,
                                   MonoString* region, bool relay_only) {
  // the editor and the game it edits share user://, but not the player
  const char* profile = Engine::properties().editor_enabled ? "editor" : "";
  Engine::matchmaking().Connect(
      {.service = {.endpoint = ToString(endpoint),
                   .game = ToString(game),
                   .build = BuildName()},
       .region = ToString(region),
       .relay_only = relay_only},
      LoadDeviceKey(*Engine::vfs(), profile));
}

bool Internals_Matchmaking_ConnectProject(MonoString* region, bool relay_only) {
  std::shared_ptr<GameInfo> info = Engine::game_info();
  if (info == nullptr || !info->matchmaking) {
    LOG_ERROR("Matchmaking is not set up, see Online in Project Settings");
    return false;
  }
  Internals_Matchmaking_Connect(ToMono(info->matchmaking->endpoint()),
                                ToMono(info->matchmaking->game()), region,
                                relay_only);
  return true;
}

void Internals_Matchmaking_Disconnect() {
  Engine::matchmaking().Disconnect();
}

bool Internals_Matchmaking_IsOnline() {
  return Engine::matchmaking().is_online();
}

MonoString* Internals_Matchmaking_GetPlayer() {
  return ToMono(Engine::matchmaking().player());
}

int Internals_Matchmaking_GetVersion() {
  return Engine::matchmaking().version();
}

void Internals_Matchmaking_Find(MonoString* queue, MonoArray* attributes,
                                MonoString* data) {
  Engine::matchmaking().Find(ToString(queue), UnpackAttributes(attributes),
                             ToString(data));
}

void Internals_Matchmaking_CancelSearch() {
  Engine::matchmaking().CancelSearch();
}

bool Internals_Matchmaking_IsSearching() {
  return Engine::matchmaking().is_searching();
}

void Internals_Matchmaking_CreateLobby(MonoArray* attributes, MonoString* data,
                                       int max_players) {
  Engine::matchmaking().CreateLobby(UnpackAttributes(attributes),
                                    ToString(data), max_players);
}

void Internals_Matchmaking_JoinLobby(MonoString* code, MonoString* data) {
  Engine::matchmaking().JoinLobby(ToString(code), ToString(data));
}

void Internals_Matchmaking_LeaveLobby() {
  Engine::matchmaking().LeaveLobby();
}

void Internals_Matchmaking_SetLobby(MonoArray* attributes) {
  Engine::matchmaking().SetLobby(UnpackAttributes(attributes));
}

void Internals_Matchmaking_SetData(MonoString* data) {
  Engine::matchmaking().SetData(ToString(data));
}

void Internals_Matchmaking_Kick(MonoString* player) {
  Engine::matchmaking().Kick(ToString(player));
}

void Internals_Matchmaking_StartLobby() {
  Engine::matchmaking().StartLobby();
}

MonoArray* Internals_Matchmaking_GetLobby() {
  const LobbyInfo* lobby = Engine::matchmaking().lobby();
  if (lobby == nullptr) {
    return nullptr;
  }
  std::vector<std::string> out{lobby->code, lobby->owner,
                               std::to_string(lobby->max_players),
                               lobby->searching ? "1" : "0"};
  PackPlayers(lobby->members, out);
  PackAttributes(lobby->attributes, out);
  return ToMono(out);
}

MonoArray* Internals_Matchmaking_GetMatch() {
  const MatchInfo* match = Engine::matchmaking().match();
  if (match == nullptr) {
    return nullptr;
  }
  std::vector<std::string> out{
      match->id, match->queue, match->host, std::to_string(match->seed),
      Engine::matchmaking().is_match_over() ? "1" : "0"};
  PackPlayers(match->players, out);
  PackAttributes(match->attributes, out);
  return ToMono(out);
}

void Internals_Matchmaking_FinishMatch(MonoArray* result) {
  nlohmann::json json = nlohmann::json::object();
  for (const auto& [name, value] : UnpackAttributes(result)) {
    std::visit([&](const auto& v) { json[name] = v; }, value);
  }
  Engine::matchmaking().FinishMatch(json);
}

void Internals_Matchmaking_LeaveMatch() {
  Engine::matchmaking().LeaveMatch();
}

bool Internals_Matchmaking_IsConnected(MonoString* player) {
  return Engine::matchmaking().IsConnected(ToString(player));
}

bool Internals_Matchmaking_Send(MonoString* player, MonoArray* data,
                                bool reliable, bool ordered, int channel) {
  return Engine::matchmaking().Send(ToString(player), ToSpan(data),
                                    ToOptions(reliable, ordered, channel));
}

bool Internals_Matchmaking_Broadcast(MonoArray* data, bool reliable,
                                     bool ordered, int channel) {
  return Engine::matchmaking().Broadcast(ToSpan(data),
                                         ToOptions(reliable, ordered, channel));
}

MonoArray* Internals_Matchmaking_Receive() {
  if (!Engine::matchmaking().Receive()) {
    return nullptr;
  }
  const std::vector<uint8_t>& data = Engine::matchmaking().received().data;
  MonoArray* out = mono_array_new(Engine::script_manager().app_domain(),
                                  mono_get_byte_class(), data.size());
  if (!data.empty()) {
    std::memcpy(mono_array_addr(out, uint8_t, 0), data.data(), data.size());
  }
  return out;
}

MonoString* Internals_Matchmaking_GetSender() {
  return ToMono(Engine::matchmaking().received().peer);
}

}  // namespace

void RegisterMatchmakingInternalCalls() {
  auto add = [](const char* name, const void* function) {
    mono_add_internal_call(
        (std::string("WieselEngine.Internals::Matchmaking_") + name).c_str(),
        function);
  };
#define WIESEL_ADD_MATCHMAKING_CALL(name) \
  add(#name, reinterpret_cast<const void*>(Internals_Matchmaking_##name))
  WIESEL_ADD_MATCHMAKING_CALL(Connect);
  WIESEL_ADD_MATCHMAKING_CALL(ConnectProject);
  WIESEL_ADD_MATCHMAKING_CALL(Disconnect);
  WIESEL_ADD_MATCHMAKING_CALL(IsOnline);
  WIESEL_ADD_MATCHMAKING_CALL(GetPlayer);
  WIESEL_ADD_MATCHMAKING_CALL(GetVersion);
  WIESEL_ADD_MATCHMAKING_CALL(Find);
  WIESEL_ADD_MATCHMAKING_CALL(CancelSearch);
  WIESEL_ADD_MATCHMAKING_CALL(IsSearching);
  WIESEL_ADD_MATCHMAKING_CALL(CreateLobby);
  WIESEL_ADD_MATCHMAKING_CALL(JoinLobby);
  WIESEL_ADD_MATCHMAKING_CALL(LeaveLobby);
  WIESEL_ADD_MATCHMAKING_CALL(SetLobby);
  WIESEL_ADD_MATCHMAKING_CALL(SetData);
  WIESEL_ADD_MATCHMAKING_CALL(Kick);
  WIESEL_ADD_MATCHMAKING_CALL(StartLobby);
  WIESEL_ADD_MATCHMAKING_CALL(GetLobby);
  WIESEL_ADD_MATCHMAKING_CALL(GetMatch);
  WIESEL_ADD_MATCHMAKING_CALL(FinishMatch);
  WIESEL_ADD_MATCHMAKING_CALL(LeaveMatch);
  WIESEL_ADD_MATCHMAKING_CALL(IsConnected);
  WIESEL_ADD_MATCHMAKING_CALL(Send);
  WIESEL_ADD_MATCHMAKING_CALL(Broadcast);
  WIESEL_ADD_MATCHMAKING_CALL(Receive);
  WIESEL_ADD_MATCHMAKING_CALL(GetSender);
#undef WIESEL_ADD_MATCHMAKING_CALL
}

}  // namespace wiesel
