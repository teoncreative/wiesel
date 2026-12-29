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

#include <deque>

#include "networking/w_matchmaking.h"
#include "networking/w_peer_mesh.h"
#include "util/w_vfs.h"
#include "w_pch.h"

namespace wiesel {

struct OnlineConfig {
  MatchmakingConfig service;
  std::string region;
  // Never tell other players this address. Needs a relay.
  bool relay_only = false;
};

// This machine's key out of user://, made the first time. Several copies of the
// game on one machine need a profile each, or they are the same player.
DeviceKey LoadDeviceKey(VirtualFileSystem& vfs, const std::string& profile);

// Online play for a game: finds a match through the service and connects its
// players to each other. For the main thread, driven by Poll().
//
// A match outlives the connection to the service, and a lost player is
// connected again when possible. kPeerLost and kPeerConnected tell the game.
class MatchmakingManager {
 public:
  void Connect(const OnlineConfig& config, DeviceKey key);
  // Gives up match, lobby and search for good. Just destroying this is like a
  // crash: the service keeps them for a while, for the player to come back.
  void Disconnect();

  // Changes with kOnline and kOffline, not in between.
  WIESEL_GETTER_FN bool is_online() const { return online_; }

  std::vector<MatchmakingEvent> Poll();

  // Poll for a game loop: messages go to Receive(), everything else to `tell`.
  void Update(const std::function<void(const MatchmakingEvent&)>& tell);
  // Moves on to the next message, false when there is none.
  bool Receive();

  WIESEL_GETTER_FN const MatchmakingEvent& received() const {
    return received_;
  }

  // These wait until this player's address is known.
  void Find(const std::string& queue, const MatchAttributes& attributes,
            const std::string& data);
  void CreateLobby(const MatchAttributes& attributes, const std::string& data,
                   int max_players);
  void JoinLobby(const std::string& code, const std::string& data);

  void CancelSearch();

  void LeaveLobby() { client_.LeaveLobby(); }

  void SetLobby(const MatchAttributes& attributes) {
    client_.SetLobby(attributes);
  }

  void SetData(const std::string& data) { client_.SetData(data); }

  void Kick(const std::string& player) { client_.Kick(player); }

  void StartLobby() { client_.StartLobby(); }

  // Host only. Players stay connected until they leave.
  void FinishMatch(const nlohmann::json& result);
  // Closes the connections to the other players. Has to come before the next
  // search.
  void LeaveMatch();

  bool Send(const std::string& peer, std::span<const uint8_t> data,
            NetworkSendOptions options) {
    return mesh_.Send(peer, data, options);
  }

  // False if it did not go to everybody who is connected.
  bool Broadcast(std::span<const uint8_t> data, NetworkSendOptions options);

  WIESEL_GETTER_FN const std::string& player() const { return player_; }

  // Null without a match.
  WIESEL_GETTER_FN const MatchInfo* match() const {
    return match_ ? &match_->info : nullptr;
  }

  WIESEL_GETTER_FN bool is_match_over() const { return match_ && match_->over; }

  // Null without a lobby.
  WIESEL_GETTER_FN const LobbyInfo* lobby() const {
    return lobby_ ? &*lobby_ : nullptr;
  }

  WIESEL_GETTER_FN bool is_searching() const { return searching_; }

  // Another number whenever match or lobby changed.
  WIESEL_GETTER_FN int version() const { return version_; }

  WIESEL_GETTER_FN bool IsConnected(const std::string& peer) const {
    return mesh_.IsConnected(peer);
  }

 private:
  using Clock = std::chrono::steady_clock;

  struct Match {
    MatchInfo info;
    // whom this player connects to: everybody, or only the host
    std::set<std::string> peers;
    bool peers_known = false;
    bool ready = false;
    // the service is done with it, the players may not be
    bool over = false;
    int repairs = 0;
    std::optional<Clock::time_point> repair_at;
  };

  void OnService(MatchmakingEvent event);
  void OnOnline(const MatchmakingEvent& event);
  void OnPeer(PeerEvent event);
  void OnGathered(const PeerGathering& gathering);
  void OnPeerConnected(const PeerEvent& event);
  void ConnectPeers(const std::vector<PeerOffer>& offers);
  void DropMatch();
  void Gather();
  void WhenGathered(const char* request, std::function<void()> action);
  std::vector<std::string> MissingPeers() const;

  MatchmakingClient client_;
  PeerMesh mesh_;
  OnlineConfig config_;
  std::string player_;
  std::vector<std::string> reflectors_;
  std::optional<Match> match_;
  std::optional<LobbyInfo> lobby_;
  bool searching_ = false;
  bool online_ = false;
  int version_ = 0;
  std::deque<MatchmakingEvent> messages_;
  MatchmakingEvent received_;
  std::string left_;  // the last match this player left
  std::vector<MatchmakingEvent> events_;

  PeerNat nat_ = PeerNat::kUnknown;
  std::optional<PeerGathering> sent_;  // on this connection to the service
  bool gathering_ = false;
  bool rejoin_ = false;  // once the next gathering is sent
  Clock::time_point next_gather_;
  std::vector<std::pair<std::string, std::function<void()>>> waiting_;
};

}  // namespace wiesel
