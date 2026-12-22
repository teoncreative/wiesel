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

#include <span>

#include "networking/w_matchmaking.h"
#include "networking/w_network.h"
#include "w_pch.h"

namespace znet::p2p {
class Agent;
}  // namespace znet::p2p

namespace wiesel {

struct PeerEvent {
  enum class Type {
    kGathered,      // gathering
    kConnected,     // peer, path
    kFailed,        // peer
    kDisconnected,  // peer
    kMessage,       // peer, data
  };

  Type type = Type::kFailed;
  std::string peer;
  PeerPath path = PeerPath::kDirect;
  PeerGathering gathering;
  std::vector<uint8_t> data;
};

// Direct connections to other players, all through one UDP socket. Knows
// nothing about who they are or why, only the offers it is given. For one
// thread; what happens on the network's thread comes out of Poll().
class PeerMesh {
 public:
  static constexpr size_t kMaxMessage = 32 * 1024;
  // the service takes no more
  static constexpr size_t kMaxCandidates = 16;

  PeerMesh();
  ~PeerMesh();
  PeerMesh(const PeerMesh&) = delete;

  bool Start();
  void Stop();

  // Finds out where this player can be reached, by asking the reflectors.
  void Gather(const std::vector<std::string>& reflectors);

  // An offer for a peer that is connected replaces the connection, unless it
  // leads to the same one. `symmetric` says that one side is behind a NAT that
  // only a relay gets through, so it is not kept waiting.
  void Connect(const PeerOffer& offer, bool symmetric);
  // What was sent right before may not arrive.
  void Disconnect(const std::string& peer);
  void DisconnectAll();

  WIESEL_GETTER_FN bool IsConnected(const std::string& peer) const;

  // False when not connected, too big, or when so much is waiting that not even
  // a reliable message was taken.
  bool Send(const std::string& peer, std::span<const uint8_t> data,
            NetworkSendOptions options);

  std::vector<PeerEvent> Poll();

 private:
  struct Inbox;
  struct Report;

  struct Link {
    // results of attempts before this one belong to an earlier link
    uint64_t first_attempt = 0;
    uint64_t last_attempt = 0;
    std::shared_ptr<znet::PeerSession> session;
  };

  void OnResolved(const Report& report, std::vector<PeerEvent>& out);

  std::unique_ptr<znet::p2p::Agent> agent_;
  std::shared_ptr<znet::Codec> codec_;
  std::shared_ptr<Inbox> inbox_;
  std::map<std::string, Link> links_;
  uint64_t attempts_ = 0;
};

}  // namespace wiesel
