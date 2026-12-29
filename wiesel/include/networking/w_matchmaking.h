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

#include <map>
#include <string>
#include <variant>

#include <nlohmann/json.hpp>

#include "w_pch.h"

// The game's side of zmustr, the matchmaking service. PROTOCOL.md in its
// repository describes the messages.
namespace wiesel {

using MatchAttribute = std::variant<bool, double, std::string>;
using MatchAttributes = std::map<std::string, MatchAttribute>;

struct MatchPlayer {
  std::string id;
  int team = 0;
  // Whatever the player sent along, a hero or a name.
  std::string data;
};

struct MatchInfo {
  std::string id;
  std::string queue;  // empty for a match out of a lobby
  std::string host;
  uint32_t seed = 0;  // the same for everybody
  MatchAttributes attributes;
  std::vector<MatchPlayer> players;
};

struct LobbyInfo {
  std::string code;
  std::string owner;
  int max_players = 0;
  MatchAttributes attributes;
  std::vector<MatchPlayer> members;
  bool searching = false;
};

enum class PeerNat { kUnknown, kEndpointIndependent, kAddressDependent };

struct PeerCandidate {
  bool reflexive = false;
  std::string address;  // 1.2.3.4:5
};

// Where this player can be reached, for the others.
struct PeerGathering {
  std::vector<PeerCandidate> candidates;
  PeerNat nat = PeerNat::kUnknown;
  std::string region;
};

// How to reach one other player.
struct PeerOffer {
  std::string peer;
  uint64_t punch_id = 0;
  bool initiator = false;
  PeerNat nat = PeerNat::kUnknown;
  std::vector<PeerCandidate> candidates;
  std::string relay_address;  // empty without a relay
  std::vector<uint8_t> relay_token;
};

enum class PeerPath { kDirect, kRelayed, kFailed };

// Something the game should know about. Which fields count depends on the type.
struct MatchmakingEvent {
  // MatchmakingEventType in Matchmaking.cs has the same order.
  enum class Type {
    kOnline,       // player, reflectors, and what it was in the middle of:
                   // queue, lobby, match
    kOffline,      // reason, final when it does not try again by itself
    kSearching,    // queue
    kSearchEnded,  // reason
    kMatched,      // match, offers
    kOffers,       // match_id, offers: somebody came back
    kMatchEnded,   // match_id, reason
    kLobby,        // lobby, after every change
    kLobbyEnded,   // reason
    kRefused,      // request, reason
    // from MatchmakingManager only
    kPeerConnected,  // peer, path
    kPeerLost,       // peer: it left, or the connection is being repaired
    kMatchReady,     // match_id: connected to everybody for the first time
    kMessage,        // peer, data
  };

  Type type = Type::kOffline;
  std::string player;
  std::string queue;
  std::string reason;
  std::string request;
  std::string match_id;
  bool final = false;
  std::vector<std::string> reflectors;
  std::optional<LobbyInfo> lobby;
  std::optional<MatchInfo> match;
  std::vector<PeerOffer> offers;
  // kMatched: the game was in it before, and lost what it knew
  bool resumed = false;
  std::string peer;
  PeerPath path = PeerPath::kDirect;
  std::vector<uint8_t> data;
};

// Empty for messages the game has no use for, and for broken ones.
std::optional<MatchmakingEvent> ParseMatchmakingMessage(
    const nlohmann::json& message);

// The key that makes this machine the same player every time.
class DeviceKey {
 public:
  static DeviceKey Create();
  static std::optional<DeviceKey> Load(std::string_view saved);

  WIESEL_GETTER_FN std::string Save() const;
  // Both in URL safe base64, as the service wants them.
  WIESEL_GETTER_FN std::string PublicKey() const;
  WIESEL_GETTER_FN std::string Sign(std::string_view message) const;

 private:
  std::array<uint8_t, 32> seed_{};
};

struct MatchmakingConfig {
  std::string endpoint;  // https://mm.irrl.dev
  std::string game;
  std::string build;  // only players with the same one meet
};

// Keeps the player connected to the service from a thread of its own: logs in,
// and connects again whenever the connection is lost. Everything here belongs
// to one thread and returns at once; what comes of it is in Poll().
class MatchmakingClient {
 public:
  MatchmakingClient() = default;
  ~MatchmakingClient();
  MatchmakingClient(const MatchmakingClient&) = delete;

  void Connect(MatchmakingConfig config, DeviceKey key);
  // Returns at once, what was requested before still goes out.
  void Disconnect();
  WIESEL_GETTER_FN bool is_online() const;

  std::vector<MatchmakingEvent> Poll();

  // Alone, or for everybody in the lobby when its owner asks.
  void Find(const std::string& queue, const MatchAttributes& attributes,
            const std::string& data);
  void CancelSearch();

  // 0 players for as many as the game allows.
  void CreateLobby(const MatchAttributes& attributes, const std::string& data,
                   int max_players);
  void JoinLobby(const std::string& code, const std::string& data);
  void LeaveLobby();
  void SetLobby(const MatchAttributes& attributes);
  void SetData(const std::string& data);
  void Kick(const std::string& player);
  void StartLobby();

  void SendGathering(const PeerGathering& gathering);
  void Report(const std::string& match, const std::string& peer, PeerPath path);
  // For fresh offers after a reconnect, once the new gathering is sent. No
  // peers for all of them.
  void Rejoin(const std::string& match, const std::vector<std::string>& peers);
  void LeaveMatch();
  void FinishMatch(const std::string& match, const nlohmann::json& result);

 private:
  struct Link;

  void Request(const char* type, nlohmann::json message = {});

  std::shared_ptr<Link> link_;
  // told to stop, but maybe still waiting for a network
  std::vector<std::shared_ptr<Link>> leaving_;
};

}  // namespace wiesel
