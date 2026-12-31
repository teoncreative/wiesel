
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "util/w_discord_rpc.h"

#ifdef WIESEL_DISCORD_RPC
#include <discord_rpc.h>
#endif

#include <algorithm>

#include "util/w_logger.h"
#include "util/w_utils.h"

namespace wiesel {

void DiscordRPC::Connect(const std::string& application_id, Owner owner) {
#ifdef WIESEL_DISCORD_RPC
  if (started_ || application_id.empty()) {
    return;
  }
  if (!std::ranges::all_of(application_id,
                           [](char c) { return c >= '0' && c <= '9'; })) {
    LOG_WARN("Not an application id of Discord: {}", application_id);
    return;
  }
  DiscordEventHandlers handlers{};
  // Without the name of the player, since logs get passed on.
  handlers.ready = [](const DiscordUser*) { LOG_INFO("Discord: connected"); };
  handlers.disconnected = [](int code, const char* message) {
    LOG_INFO("Discord: disconnected, {} ({})", message, code);
  };
  handlers.errored = [](int code, const char* message) {
    LOG_WARN("Discord: {} ({})", message, code);
  };
  // Not registered as a program that Discord can start, which would leave an
  // entry on the computer of the player.
  Discord_Initialize(application_id.c_str(), &handlers, 0, nullptr);
  started_ = true;
  owner_ = owner;
#endif
}

void DiscordRPC::Disconnect() {
#ifdef WIESEL_DISCORD_RPC
  if (started_) {
    Discord_ClearPresence();
    Discord_Shutdown();
    started_ = false;
  }
#endif
}

void DiscordRPC::Show(const DiscordStatus& status) {
  // What Discord takes, in bytes. A key of an image that is cut would name
  // another one, so those are left out.
  static constexpr size_t kMaxText = 128;
  static constexpr size_t kMaxImage = 256;
  auto image = [](const std::string& key) {
    return key.size() <= kMaxImage ? key : "";
  };
  wanted_ = {
      .details = TruncateUtf8(status.details, kMaxText),
      .state = TruncateUtf8(status.state, kMaxText),
      .large_image = image(status.large_image),
      .large_text = TruncateUtf8(status.large_text, kMaxText),
      .small_image = image(status.small_image),
      .small_text = TruncateUtf8(status.small_text, kMaxText),
      .since = status.since,
      .players = status.players,
      .most_players = status.most_players,
  };
}

void DiscordRPC::Update(Clock::time_point now) {
#ifdef WIESEL_DISCORD_RPC
  if (!started_) {
    return;
  }
  Discord_RunCallbacks();
  if (wanted_ == sent_ || now < next_update_) {
    return;
  }
  sent_ = wanted_;
  next_update_ = now + kUpdateInterval;
  if (sent_ == DiscordStatus{}) {
    Discord_ClearPresence();
    return;
  }
  DiscordRichPresence presence{};
  presence.details = sent_.details.c_str();
  presence.state = sent_.state.c_str();
  presence.largeImageKey = sent_.large_image.c_str();
  presence.largeImageText = sent_.large_text.c_str();
  presence.smallImageKey = sent_.small_image.c_str();
  presence.smallImageText = sent_.small_text.c_str();
  presence.startTimestamp = sent_.since;
  if (sent_.most_players > 0) {
    presence.partySize = std::clamp(sent_.players, 1, sent_.most_players);
    presence.partyMax = sent_.most_players;
  }
  Discord_UpdatePresence(&presence);
#endif
}

}  // namespace wiesel
