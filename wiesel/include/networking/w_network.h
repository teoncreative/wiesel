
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

#include "w_pch.h"

namespace znet {
class Buffer;
class Codec;
class Packet;
class PeerSession;
class PacketSerializerBase;
using PacketId = uint64_t;
}  // namespace znet

namespace wiesel {

enum class NetworkRole {
  kNone = 0,
  kServer = 1,
  kClient = 2,
  kListenServer = 3,
};

// How one packet should be delivered. Maps onto znet's SendOptions.
//
// Only the ZDT transport honors these. TCP has a single ordered stream and
// ignores all three, so a send that asked for unreliable delivery on its own
// channel silently gets reliable delivery sharing everyone else's. Nothing
// reports this, so treat the options as a request, not a guarantee.
//
// Defaults match TCP's behavior, which means a call site that passes nothing
// keeps the semantics it had before channels existed.
struct NetworkSendOptions {
  // Retransmit until acknowledged.
  bool reliable = true;
  // Deliver in send order. Without `reliable` this means *sequenced* rather
  // than ordered: a packet older than one already delivered is dropped instead
  // of held, since waiting for a retransmit that will never come would stall
  // the channel.
  bool ordered = true;
  // Which of znet's 256 channels to send on. Channels have independent
  // sequence spaces, so ordered traffic on one never waits behind another.
  // Allocated lazily, so unused ones cost nothing.
  uint8_t channel = 0;
};

// Channel assignments for engine traffic. Kept apart so that a burst of state
// snapshots cannot delay an RPC or a spawn, which is the whole reason to have
// more than one channel.
enum : uint8_t {
  // Entity lifecycle: spawn, destroy, ownership, scene load.
  kNetworkChannelControl = 0,
  // Entity state snapshots.
  kNetworkChannelState = 1,
  // Entity-scoped RPCs.
  kNetworkChannelRpc = 2,
  // Synced variables.
  kNetworkChannelSyncVar = 3,
  // First channel not used by the engine. Game code starts here.
  kNetworkChannelGame = 4,
};

// One constant per class of engine traffic, built once here rather than at each
// send. Game code should follow the same pattern: declare the handful of
// policies it needs as constants on kNetworkChannelGame or above, and pass
// those, rather than assembling options at the call site.

// Entity lifecycle. Loss cannot be recovered by a later packet: a missed spawn
// leaves an entity that never appears, a missed destroy one that never leaves.
inline constexpr NetworkSendOptions kNetworkSendControl{
    .reliable = true, .ordered = true, .channel = kNetworkChannelControl};

// Entity state snapshots. Unreliable and ordered means *sequenced*: a dropped
// snapshot is not retransmitted because the next tick already carries a newer
// value, and one that arrives late is discarded for the same reason.
inline constexpr NetworkSendOptions kNetworkSendState{
    .reliable = false, .ordered = true, .channel = kNetworkChannelState};

// RPCs. A dropped call is never reissued, so it has to arrive.
inline constexpr NetworkSendOptions kNetworkSendRpc{
    .reliable = true, .ordered = true, .channel = kNetworkChannelRpc};

// Synced variables. Sent as deltas against last-sent state, so a dropped
// update is lost until the value happens to change again.
inline constexpr NetworkSendOptions kNetworkSendSyncVar{
    .reliable = true, .ordered = true, .channel = kNetworkChannelSyncVar};

enum class NetworkTransport {
  // znet Datagram Transport: reliable UDP with 256 independent channels.
  // The only transport that honors NetworkSendOptions.
  kZdt = 0,
  // One ordered TCP stream. Ignores NetworkSendOptions entirely, so every
  // send becomes reliable and ordered and shares one head-of-line queue.
  // Kept as a fallback for networks that block UDP.
  kTcp = 1,
};

struct NetworkServerConfig {
  std::string bind_ip = "0.0.0.0";
  uint16_t port = 25000;
  int timeout_seconds = 10;
  NetworkTransport transport = NetworkTransport::kZdt;
};

struct NetworkClientConfig {
  std::string server_ip = "127.0.0.1";
  uint16_t port = 25000;
  int timeout_seconds = 10;
  NetworkTransport transport = NetworkTransport::kZdt;
};

using SessionSetupCallback =
    std::function<void(std::shared_ptr<znet::PeerSession>)>;

class NetworkManager {
 public:
  NetworkManager();
  ~NetworkManager();

  bool Init();
  void Shutdown();

  bool StartServer(const NetworkServerConfig& config);
  void StopServer();

  bool ConnectToServer(const NetworkClientConfig& config);
  void Disconnect();

  void RegisterPacket(znet::PacketId id,
                      std::unique_ptr<znet::PacketSerializerBase> serializer);

  void SetSessionSetupCallback(SessionSetupCallback callback);

  WIESEL_GETTER_FN std::shared_ptr<znet::PeerSession> GetSession(
      uint64_t session_id) const;
  WIESEL_GETTER_FN std::shared_ptr<znet::PeerSession> GetServerSession() const;

  void Broadcast(std::shared_ptr<znet::Packet> packet,
                 NetworkSendOptions options = {});
  void SendTo(uint64_t session_id, std::shared_ptr<znet::Packet> packet,
              NetworkSendOptions options = {});
  // Client -> server. No-op when not connected to a server.
  void SendToServer(std::shared_ptr<znet::Packet> packet,
                    NetworkSendOptions options = {});
  void ForEachSession(
      std::function<void(uint64_t, std::shared_ptr<znet::PeerSession>)> fn)
      const;

  // RPCs (entity-scoped)
  // The options come from the RPC's own declaration on the scripting side, so
  // a call sent every tick can opt out of retransmission without every call
  // site having to know about channels.
  void SendServerRpc(uint32_t net_id, const std::string& rpc_name,
                     std::shared_ptr<znet::Buffer> args = nullptr,
                     NetworkSendOptions options = kNetworkSendRpc);
  void SendClientRpc(uint32_t net_id, const std::string& rpc_name,
                     std::shared_ptr<znet::Buffer> args = nullptr,
                     NetworkSendOptions options = kNetworkSendRpc);

  void SetTickRate(int ticks_per_second);
  WIESEL_GETTER_FN int tick_rate() const;
  WIESEL_GETTER_FN float tick_interval() const;

  // How fast a predicted entity is walked toward the authoritative pose, per
  // second, and the error past which it snaps instead. Both are feel values:
  // too slow and the host's weight never reaches the player, too fast and a
  // laggy connection reads as rubber banding.
  WIESEL_GETTER_FN float prediction_blend() const { return prediction_blend_; }
  WIESEL_GETTER_FN float prediction_snap_distance() const {
    return prediction_snap_distance_;
  }
  void set_prediction_blend(float v) { prediction_blend_ = v; }
  void set_prediction_snap_distance(float v) { prediction_snap_distance_ = v; }

  // C++ callback registration
  using NetworkEventCallback = std::function<void(uint64_t)>;
  using NetworkSimpleCallback = std::function<void()>;
  void OnClientConnected(NetworkEventCallback callback);
  void OnClientDisconnected(NetworkEventCallback callback);
  void OnConnectedToServer(NetworkSimpleCallback callback);
  void OnDisconnectedFromServer(NetworkSimpleCallback callback);

  WIESEL_GETTER_FN bool is_server() const;
  WIESEL_GETTER_FN bool is_client() const;
  WIESEL_GETTER_FN bool is_connected() const;
  WIESEL_GETTER_FN NetworkRole role() const;
  WIESEL_GETTER_FN uint64_t local_session_id() const;

  void Update();

 private:
  float prediction_blend_ = 8.0f;
  float prediction_snap_distance_ = 2.0f;
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace wiesel
