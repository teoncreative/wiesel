//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "networking/w_matchmaking_settings.h"

#include "networking/w_web_client.h"

namespace wiesel {

namespace {

constexpr size_t kMaxName = 32;

// What the service takes for games, queues and attributes.
bool IsName(const std::string& name) {
  return !name.empty() && name.size() <= kMaxName &&
         std::ranges::all_of(name, [](char c) {
           return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                  c == '-' || c == '_';
         });
}

std::string Text(const nlohmann::json& from, const char* key) {
  auto it = from.find(key);
  return it != from.end() && it->is_string() ? it->get<std::string>() : "";
}

}  // namespace

MatchmakingSettings MatchmakingSettings::Create(const std::string& game_name) {
  std::string id;
  for (char c : game_name) {
    c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    if (IsName(std::string(1, c))) {
      id += c;
    } else if (!id.empty() && !id.ends_with('-')) {
      id += '-';
    }
  }
  id.resize(std::min(id.size(), kMaxName));
  while (id.ends_with('-')) {
    id.pop_back();
  }
  return {.rules = {{"endpoint", "https://mm.irrl.dev"},
                    {"game", id.empty() ? "game" : id},
                    {"queues", {{"duo", {{"players", {2, 2}}}}}}}};
}

std::string MatchmakingSettings::endpoint() const {
  return Text(rules, "endpoint");
}

std::string MatchmakingSettings::game() const {
  return Text(rules, "game");
}

std::string MatchmakingSettings::domain() const {
  auto address = WebAddress::Parse(endpoint());
  return address ? address->host : "";
}

std::vector<std::string> MatchmakingSettings::Check() const {
  std::vector<std::string> out;
  auto address = WebAddress::Parse(endpoint());
  if (!address) {
    out.push_back("The server address has to look like https://mm.irrl.dev");
  } else if (!address->secure) {
    out.push_back("The server address should start with https://");
  }
  if (!IsName(game())) {
    out.push_back(
        "The game id can only have lowercase letters, digits, - and _");
  }
  auto queues = rules.find("queues");
  if (queues != rules.end() && queues->is_object()) {
    for (const auto& [name, queue] : queues->items()) {
      if (!IsName(name)) {
        out.push_back("Queue \"" + name +
                      "\": only lowercase letters, digits, - and _");
      }
      auto players = queue.find("players");
      if (players == queue.end() || !players->is_array() ||
          players->size() != 2 || !(*players)[0].is_number_integer() ||
          !(*players)[1].is_number_integer()) {
        out.push_back("Queue \"" + name + "\" has no number of players");
      } else if ((*players)[0] < 1 || (*players)[1] < 2 ||
                 (*players)[0] > (*players)[1]) {
        out.push_back("Queue \"" + name +
                      "\": the number of players makes no sense");
      }
    }
  }
  return out;
}

}  // namespace wiesel
