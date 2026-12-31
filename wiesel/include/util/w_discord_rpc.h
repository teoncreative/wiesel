
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#pragma once

#include <chrono>
#include <cstdint>
#include <string>

namespace wiesel {

// What a Discord profile shows about a game. Texts are cut to what Discord
// takes, images are keys of the developer portal or https addresses.
struct DiscordStatus {
  std::string details;  // the first line
  std::string state;    // the second one
  std::string large_image;
  std::string large_text;
  std::string small_image;
  std::string small_text;
  int64_t since = 0;  // seconds since 1970 that a clock counts from, 0 = none
  int players = 0;
  int most_players = 0;  // 0 leaves the players out

  bool operator==(const DiscordStatus&) const = default;
};

// The status in the Discord that runs on this computer. Without Discord, an
// application id or WIESEL_ENABLE_DISCORD_RPC nothing happens, and when Discord
// is started later it connects then, within a minute.
class DiscordRPC {
 public:
  using Clock = std::chrono::steady_clock;
  enum class Owner : uint8_t { kEditor, kGame };

  // Discord takes 5 updates within 20 seconds.
  static constexpr std::chrono::milliseconds kUpdateInterval{4500};

  DiscordRPC() = default;
  ~DiscordRPC() { Disconnect(); }

  DiscordRPC(const DiscordRPC&) = delete;
  DiscordRPC& operator=(const DiscordRPC&) = delete;

  // Once, for as long as the program runs.
  void Connect(const std::string& application_id, Owner owner);
  void Disconnect();

  // Whether scripts may change the status. The editor shows its own.
  bool BelongsToGame() const { return started_ && owner_ == Owner::kGame; }

  void Show(const DiscordStatus& status);
  void Clear() { Show({}); }

  // Every frame. Of several changes in a short time it sends the last one.
  void Update(Clock::time_point now = Clock::now());

 private:
  bool started_ = false;
  Owner owner_ = Owner::kEditor;
  DiscordStatus wanted_;
  DiscordStatus sent_;
  Clock::time_point next_update_;
};

}  // namespace wiesel
