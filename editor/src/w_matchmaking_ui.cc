//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "w_matchmaking_ui.h"

#include <imgui.h>
#include <misc/cpp/imgui_stdlib.h>

#include "ui/w_ui_field.h"
#include "util/imgui/imgui_lucide.h"
#include "util/w_command.h"
#include "util/w_dialogs.h"
#include "w_matchmaking_export.h"

namespace wiesel::editor {

namespace {

using json = nlohmann::json;
using ui::field::PrefixLabel;

void Hint(const char* text) {
  if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
    ImGui::SetTooltip("%s", text);
  }
}

// The value of a key, or what the service assumes without one.
template <typename T>
T Value(const json& from, const char* key, T fallback) {
  auto it = from.find(key);
  if (it == from.end()) {
    return fallback;
  }
  try {
    return it->get<T>();
  } catch (const json::exception&) {
    return fallback;
  }
}

bool TextField(const char* label, json& at, const char* key, const char* hint) {
  std::string text = Value<std::string>(at, key, "");
  if (!ImGui::InputText(PrefixLabel(label).c_str(), &text)) {
    Hint(hint);
    return false;
  }
  at[key] = text;
  return true;
}

bool NumberField(const char* label, json& at, const char* key, int fallback,
                 int least, int most, const char* hint) {
  int number = Value(at, key, fallback);
  if (!ImGui::InputInt(PrefixLabel(label).c_str(), &number)) {
    Hint(hint);
    return false;
  }
  at[key] = std::clamp(number, least, most);
  return true;
}

bool FlagField(const char* label, json& at, const char* key, bool fallback,
               const char* hint) {
  bool flag = Value(at, key, fallback);
  if (!ImGui::Checkbox(PrefixLabel(label).c_str(), &flag)) {
    Hint(hint);
    return false;
  }
  at[key] = flag;
  return true;
}

bool TopologyField(json& at) {
  constexpr const char* kNames[] = {"Everybody to the host",
                                    "Everybody to everybody"};
  int index = Value<std::string>(at, "topology", "star") == "mesh" ? 1 : 0;
  if (!ImGui::Combo(PrefixLabel("Connections").c_str(), &index, kNames, 2)) {
    return false;
  }
  at["topology"] = index == 1 ? "mesh" : "star";
  return true;
}

// A list of names, written with commas in between.
bool NamesField(const char* label, json& at, const char* key,
                const char* hint) {
  std::string text;
  for (const std::string& name : Value(at, key, std::vector<std::string>{})) {
    text += (text.empty() ? "" : ", ") + name;
  }
  bool changed = ImGui::InputText(PrefixLabel(label).c_str(), &text,
                                  ImGuiInputTextFlags_EnterReturnsTrue);
  changed |= ImGui::IsItemDeactivatedAfterEdit();
  Hint(hint);
  if (!changed) {
    return false;
  }
  json names = json::array();
  std::string name;
  for (char c : text + ",") {
    if (c != ',' && c != ' ') {
      name += c;
    } else if (!name.empty()) {
      names.push_back(std::exchange(name, {}));
    }
  }
  at[key] = names;
  return true;
}

bool PlayersField(json& queue) {
  auto players = Value(queue, "players", std::array<int, 2>{2, 2});
  if (!ImGui::InputInt2(PrefixLabel("Players").c_str(), players.data())) {
    Hint("Fewest and most in a match.");
    return false;
  }
  players[0] = std::clamp(players[0], 1, 64);
  players[1] = std::clamp(players[1], std::max(players[0], 2), 64);
  queue["players"] = players;
  return true;
}

// Attributes a search stops insisting on after a while.
bool WidenField(json& queue) {
  bool changed = false;
  json widen = queue.value("widen", json::array());
  auto same = Value(queue, "same", std::vector<std::string>{});
  for (size_t i = 0; i < widen.size(); i++) {
    ImGui::PushID(static_cast<int>(i));
    std::string name = Value<std::string>(widen[i], "drop", "");
    int after = Value(widen[i], "after", 30);
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7);
    if (ImGui::BeginCombo("##name", name.c_str())) {
      for (const std::string& option : same) {
        if (ImGui::Selectable(option.c_str(), option == name)) {
          widen[i]["drop"] = option;
          changed = true;
        }
      }
      ImGui::EndCombo();
    }
    ImGui::SameLine();
    ImGui::TextUnformatted("after");
    ImGui::SameLine();
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7);
    if (ImGui::InputInt("s", &after)) {
      widen[i]["after"] = std::clamp(after, 0, 3600);
      changed = true;
    }
    ImGui::SameLine();
    if (ImGui::SmallButton(ICON_LC_X)) {
      widen.erase(i);
      changed = true;
      i--;
    }
    ImGui::PopID();
  }
  if (!same.empty()) {
    if (ImGui::SmallButton(ICON_LC_PLUS " Stop insisting")) {
      widen.push_back({{"after", 30}, {"drop", same.front()}});
      changed = true;
    }
    Hint("After this long, players meet although they do not agree.");
  }
  if (changed) {
    queue["widen"] = widen;
  }
  return changed;
}

// Numbers that have to be close to each other.
bool NearField(json& queue) {
  bool changed = false;
  json near_rules = queue.value("near", json::object());
  std::string removed;
  std::pair<std::string, std::string> renamed;
  for (auto& [name, rule] : near_rules.items()) {
    ImGui::PushID(name.c_str());
    std::string text = name;
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7);
    ImGui::InputText("##name", &text);
    if (ImGui::IsItemDeactivatedAfterEdit() && !text.empty() &&
        !near_rules.contains(text)) {
      renamed = {name, text};
    }
    ImGui::SameLine();
    double within = Value(rule, "within", 100.0);
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5);
    if (ImGui::InputDouble("##within", &within, 0, 0, "%.0f")) {
      rule["within"] = std::max(within, 0.0);
      changed = true;
    }
    Hint("Largest difference in a match.");
    ImGui::SameLine();
    double grow = Value(rule, "grow", 0.0);
    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 5);
    if (ImGui::InputDouble("/s", &grow, 0, 0, "+%.0f")) {
      rule["grow"] = std::max(grow, 0.0);
      changed = true;
    }
    Hint("How much more is fine for every second of waiting.");
    ImGui::SameLine();
    if (ImGui::SmallButton(ICON_LC_X)) {
      removed = name;
    }
    ImGui::PopID();
  }
  if (!removed.empty()) {
    near_rules.erase(removed);
    changed = true;
  }
  if (!renamed.second.empty()) {
    near_rules[renamed.second] = near_rules[renamed.first];
    near_rules.erase(renamed.first);
    changed = true;
  }
  if (ImGui::SmallButton(ICON_LC_PLUS " Close numbers") &&
      !near_rules.contains("rating")) {
    near_rules["rating"] = {{"within", 100}, {"grow", 5}};
    changed = true;
  }
  Hint("Like a rating: players only meet when theirs are close.");
  if (changed) {
    queue["near"] = near_rules;
  }
  return changed;
}

bool QueueFields(json& queue) {
  bool changed = PlayersField(queue);
  changed |=
      NumberField("Start early after", queue, "start_below_max_after", 15, 0,
                  3600, "Seconds until a match starts without being full.");
  changed |= NumberField("Give up after", queue, "timeout", 300, 10, 86400,
                         "Seconds until a search ends without a match.");
  changed |= NumberField("Teams", queue, "teams", 1, 1, 16,
                         "Of equal size. A lobby always stays in one.");
  changed |= TopologyField(queue);
  changed |= NamesField("Has to be the same", queue, "same",
                        "Attributes everybody in a match agrees on, like map, "
                        "with commas in between.");
  changed |= WidenField(queue);
  changed |= NearField(queue);
  return changed;
}

bool QueueList(json& rules) {
  json& queues = rules["queues"];
  if (!queues.is_object()) {
    queues = json::object();
  }
  bool changed = false;
  std::string removed;
  std::pair<std::string, std::string> renamed;
  for (auto& [name, queue] : queues.items()) {
    ImGui::PushID(name.c_str());
    if (ImGui::TreeNodeEx(
            "queue", ImGuiTreeNodeFlags_Framed | ImGuiTreeNodeFlags_DefaultOpen,
            "%s", name.c_str())) {
      std::string text = name;
      ImGui::InputText(PrefixLabel("Name").c_str(), &text);
      if (ImGui::IsItemDeactivatedAfterEdit() && !text.empty() &&
          !queues.contains(text)) {
        renamed = {name, text};
      }
      changed |= QueueFields(queue);
      if (ImGui::SmallButton(ICON_LC_TRASH_2 " Remove queue")) {
        removed = name;
      }
      ImGui::TreePop();
    }
    ImGui::PopID();
  }
  if (!removed.empty()) {
    queues.erase(removed);
    changed = true;
  }
  if (!renamed.second.empty()) {
    queues[renamed.second] = queues[renamed.first];
    queues.erase(renamed.first);
    changed = true;
  }
  if (ImGui::Button(ICON_LC_PLUS " Add queue")) {
    std::string name = "queue";
    for (int i = 2; queues.contains(name); i++) {
      name = "queue-" + std::to_string(i);
    }
    queues[name] = {{"players", {2, 2}}};
    changed = true;
  }
  return changed;
}

}  // namespace

bool RenderMatchmakingSettings(std::optional<MatchmakingSettings>& settings,
                               const std::string& game_name) {
  if (!settings) {
    ImGui::TextWrapped(
        "Players find each other through a small server of your own and are "
        "then connected directly. Scripts use Matchmaking.Connect().");
    if (ImGui::Button("Set Up Matchmaking")) {
      settings = MatchmakingSettings::Create(game_name);
      return true;
    }
    return false;
  }
  json& rules = settings->rules;
  bool changed = TextField("Server", rules, "endpoint",
                           "Where the game finds it, with https:// in front.");
  changed |= TextField("Game id", rules, "game",
                       "One server can serve several games. Players of "
                       "different ones never meet.");

  ImGui::SeparatorText("Queues");
  changed |= QueueList(rules);

  ImGui::SeparatorText("Lobbies");
  ImGui::PushID("lobbies");
  json lobbies = rules.value("lobbies", json::object());
  bool lobbies_changed = FlagField("Enabled", lobbies, "enabled", true,
                                   "Players can open one and invite others.");
  if (Value(lobbies, "enabled", true)) {
    lobbies_changed |= NumberField("Most players", lobbies, "max_players", 8, 2,
                                   64, "In one lobby.");
  }
  if (lobbies_changed) {
    rules["lobbies"] = lobbies;
    changed = true;
  }

  ImGui::PopID();

  ImGui::SeparatorText("Relay");
  ImGui::PushID("relay");
  json relay = rules.value("relay", json::object());
  bool relay_changed = FlagField("Enabled", relay, "enabled", true,
                                 "Their traffic goes through the server.");
  if (Value(relay, "enabled", true)) {
    relay_changed |=
        NumberField("Limit in kbit/s", relay, "max_kbps_per_pair", 256, 0,
                    1000000, "For each pair of players, 0 for none.");
  }
  if (relay_changed) {
    rules["relay"] = relay;
    changed = true;
  }
  ImGui::PopID();

  ImGui::Separator();
  std::vector<std::string> mistakes = settings->Check();
  for (const std::string& mistake : mistakes) {
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.95f, 0.65f, 0.25f, 1.0f));
    ImGui::TextWrapped("%s %s", ICON_LC_TRIANGLE_ALERT, mistake.c_str());
    ImGui::PopStyleColor();
  }
  ImGui::BeginDisabled(!mistakes.empty());
  if (ImGui::Button(ICON_LC_SERVER "  Export Server...", ImVec2(-1, 0))) {
    ExportMatchmakingServerDialog(*settings);
  }
  ImGui::EndDisabled();
  Hint("A folder to copy to a Linux machine and start with Docker.");
  if (ImGui::Button(ICON_LC_TRASH_2 "  Remove From Project")) {
    ImGui::OpenPopup("remove");
  }
  if (ImGui::BeginPopup("remove")) {
    ImGui::TextUnformatted("The queues are gone then.");
    if (ImGui::Button("Remove")) {
      settings.reset();
      changed = true;
    }
    ImGui::EndPopup();
  }
  return changed;
}

void ExportMatchmakingServerDialog(const MatchmakingSettings& settings) {
  std::filesystem::path zmustr = FindZmustr();
  if (zmustr.empty()) {
    DCON_LOG_ERROR(
        "The server's sources are missing. Get them with: git submodule "
        "update --init vendor/zmustr");
    return;
  }
  dialogs::SelectFolderDialog([settings, zmustr](const std::string& selected) {
    if (selected.empty()) {
      return;
    }
    // right into an older export, or into a new folder
    std::filesystem::path folder = selected;
    if (folder.filename() != "matchmaking-server") {
      folder /= "matchmaking-server";
    }
    std::string error;
    if (ExportMatchmakingServer(settings, zmustr, folder, error)) {
      DCON_LOG_INFO(
          "Exported the server to {}. README.md in there says how to run it",
          folder.string());
    } else {
      DCON_LOG_ERROR("Cannot export the server: {}", error);
    }
  });
}

}  // namespace wiesel::editor
