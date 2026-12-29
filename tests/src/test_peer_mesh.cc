//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

// Like test_matchmaking.cc, the ones at the end need tests/matchmaking.sh.

#include <deque>
#include <fstream>

#include "networking/w_matchmaking_manager.h"
#include "networking/w_peer_mesh.h"
#include "w_test.h"
#include "znet/init.h"
#include "znet/p2p/traversal_server.h"

using namespace wiesel;

namespace {

using Bytes = std::vector<uint8_t>;

Bytes ToBytes(const std::string& text) {
  return {text.begin(), text.end()};
}

// Hands out events of one type. While one waits all of them are polled, like
// games that all keep running.
template <typename Source, typename Event>
struct Listener {
  explicit Listener(Source& source) : source(source) { All().push_back(this); }

  ~Listener() { std::erase(All(), this); }

  Listener(const Listener&) = delete;

  static std::vector<Listener*>& All() {
    static std::vector<Listener*> all;
    return all;
  }

  std::optional<Event> Wait(
      typename Event::Type type,
      std::chrono::milliseconds patience = std::chrono::seconds(8)) {
    auto deadline = std::chrono::steady_clock::now() + patience;
    while (true) {
      for (Listener* listener : All()) {
        for (Event& event : listener->source.Poll()) {
          listener->events.push_back(std::move(event));
        }
      }
      while (!events.empty()) {
        Event event = std::move(events.front());
        events.pop_front();
        if (event.type == type) {
          return event;
        }
        skipped.push_back(event.type);
      }
      if (std::chrono::steady_clock::now() > deadline) {
        return std::nullopt;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
  }

  Source& source;
  std::deque<Event> events;
  std::vector<typename Event::Type> skipped;
};

struct Peer {
  explicit Peer(std::string name) : name(std::move(name)), events(mesh) {
    mesh.Start();
    mesh.Gather({});
    gathering = events.Wait(PeerEvent::Type::kGathered)->gathering;
  }

  PeerOffer Offer(uint64_t punch_id, bool initiator) const {
    return {.peer = name,
            .punch_id = punch_id,
            .initiator = initiator,
            .candidates = gathering.candidates};
  }

  std::string name;
  PeerMesh mesh;
  Listener<PeerMesh, PeerEvent> events;
  PeerGathering gathering;
};

void Introduce(Peer& a, Peer& b, uint64_t punch_id) {
  a.mesh.Connect(b.Offer(punch_id, true), false);
  b.mesh.Connect(a.Offer(punch_id, false), false);
}

using PeerType = PeerEvent::Type;

}  // namespace

WIESEL_TEST(PeersTalkDirectly) {
  Peer a("a");
  Peer b("b");
  EXPECT_TRUE(!a.gathering.candidates.empty());
  EXPECT_TRUE(!a.mesh.Send("b", ToBytes("early"), {}));
  Introduce(a, b, 1);
  auto connected = a.events.Wait(PeerType::kConnected);
  EXPECT_TRUE(connected && connected->peer == "b");
  EXPECT_TRUE(connected->path == PeerPath::kDirect);
  EXPECT_TRUE(b.events.Wait(PeerType::kConnected).has_value());
  EXPECT_TRUE(a.mesh.IsConnected("b") && !a.mesh.IsConnected("c"));

  // in order, whatever their size
  Bytes large(PeerMesh::kMaxMessage);
  for (size_t i = 0; i < large.size(); i++) {
    large[i] = static_cast<uint8_t>(i * 31 + i / 256);
  }
  EXPECT_TRUE(a.mesh.Send("b", ToBytes("first"), {}));
  EXPECT_TRUE(a.mesh.Send("b", large, {}));
  EXPECT_TRUE(a.mesh.Send("b", {}, {}));
  EXPECT_TRUE(!a.mesh.Send("b", Bytes(large.size() + 1), {}));
  auto message = b.events.Wait(PeerType::kMessage);
  EXPECT_TRUE(message && message->peer == "a");
  EXPECT_TRUE(message->data == ToBytes("first"));
  EXPECT_TRUE(b.events.Wait(PeerType::kMessage)->data == large);
  EXPECT_TRUE(b.events.Wait(PeerType::kMessage)->data.empty());

  b.mesh.Disconnect("a");
  EXPECT_TRUE(a.events.Wait(PeerType::kDisconnected)->peer == "b");
  EXPECT_TRUE(!a.mesh.IsConnected("b"));
  // whoever hung up knows
  EXPECT_TRUE(
      !b.events.Wait(PeerType::kDisconnected, std::chrono::milliseconds(100)));
}

WIESEL_TEST(PeersThatCannotBeReachedFail) {
  Peer a("a");
  // neither a way there nor a relay
  a.mesh.Connect({.peer = "b", .punch_id = 1, .initiator = true}, false);
  EXPECT_TRUE(a.events.Wait(PeerType::kFailed)->peer == "b");
  // names are never looked up
  a.mesh.Connect({.peer = "c",
                  .punch_id = 2,
                  .initiator = true,
                  .candidates = {{true, "ad.de:80"},
                                 {true, "localhost:80"},
                                 {true, "127.0.0.1"},
                                 {true, "127.0.0.1:0"},
                                 {true, "127.0.0.1:99999"}}},
                 false);
  EXPECT_TRUE(
      a.events.Wait(PeerType::kFailed, std::chrono::milliseconds(500))->peer ==
      "c");
}

WIESEL_TEST(ANewOfferReplacesTheConnection) {
  Peer a("a");
  Peer before("b");
  Introduce(a, before, 1);
  EXPECT_TRUE(a.events.Wait(PeerType::kConnected).has_value());
  EXPECT_TRUE(before.events.Wait(PeerType::kConnected).has_value());

  // to the same place: nothing changes
  Introduce(a, before, 2);
  EXPECT_TRUE(
      !a.events.Wait(PeerType::kConnected, std::chrono::milliseconds(400)));
  EXPECT_TRUE(a.events.skipped.empty() && a.mesh.IsConnected("b"));
  EXPECT_TRUE(a.mesh.Send("b", ToBytes("still"), {}));
  EXPECT_TRUE(before.events.Wait(PeerType::kMessage).has_value());

  // the player started over somewhere else
  Peer after("b");
  Introduce(a, after, 3);
  EXPECT_TRUE(a.events.Wait(PeerType::kDisconnected).has_value());
  EXPECT_TRUE(a.events.Wait(PeerType::kConnected).has_value());
  EXPECT_TRUE(after.events.Wait(PeerType::kConnected).has_value());
  before.mesh.Send("a", ToBytes("old"), {});
  EXPECT_TRUE(after.mesh.Send("a", ToBytes("new"), {}));
  EXPECT_TRUE(a.events.Wait(PeerType::kMessage)->data == ToBytes("new"));
  EXPECT_TRUE(before.events.Wait(PeerType::kDisconnected).has_value());
  EXPECT_TRUE(a.mesh.IsConnected("b"));
}

WIESEL_TEST(TheRelayCarriesWhatNothingElseDoes) {
  znet::Init();
  znet::p2p::TraversalServerConfig config;
  config.bind_address = "127.0.0.1";
  config.port = 0;
  znet::p2p::TraversalServer relay(config);
  EXPECT_TRUE(relay.Start() == znet::Result::Success);
  znet::p2p::RelayPairing pairing;
  EXPECT_TRUE(relay.relay()->Allocate(pairing) == znet::Result::Success);
  Peer a("a");
  Peer b("b");
  auto offer = [&](const std::string& peer, size_t side) {
    const auto& token = pairing.tokens[side].bytes;
    return PeerOffer{.peer = peer,
                     .punch_id = 1,
                     .initiator = side == 0,
                     // nobody there
                     .candidates = {{false, "127.0.0.1:9"}},
                     .relay_address = relay.address()->readable(),
                     .relay_token = {token.begin(), token.end()}};
  };
  a.mesh.Connect(offer("b", 0), true);
  b.mesh.Connect(offer("a", 1), true);
  EXPECT_TRUE(a.events.Wait(PeerType::kConnected)->path == PeerPath::kRelayed);
  EXPECT_TRUE(b.events.Wait(PeerType::kConnected)->path == PeerPath::kRelayed);
  EXPECT_TRUE(b.mesh.Send("a", ToBytes("around the corner"), {}));
  EXPECT_TRUE(a.events.Wait(PeerType::kMessage)->data.size() == 17);
}

WIESEL_TEST(TheDeviceKeyStaysTheSame) {
  auto root = std::filesystem::temp_directory_path() / "wiesel_device_key";
  std::filesystem::remove_all(root);
  std::filesystem::create_directories(root);
  VirtualFileSystem vfs;
  // nowhere to write: playable, but only for now
  std::string lost = LoadDeviceKey(vfs, "").PublicKey();
  EXPECT_TRUE(LoadDeviceKey(vfs, "").PublicKey() != lost);

  vfs.Mount(VirtualFileSystem::kUserMount, root);
  std::string key = LoadDeviceKey(vfs, "").PublicKey();
  EXPECT_TRUE(LoadDeviceKey(vfs, "").PublicKey() == key);
  std::string second = LoadDeviceKey(vfs, "2").PublicKey();
  EXPECT_TRUE(second != key);
  EXPECT_TRUE(LoadDeviceKey(vfs, "2").PublicKey() == second);
  EXPECT_TRUE(vfs.WriteUserFile("user://player.key", "garbage"));
  EXPECT_TRUE(LoadDeviceKey(vfs, "").PublicKey() != key);
  std::filesystem::remove_all(root);
}

namespace {

using Type = MatchmakingEvent::Type;

const char* Service() {
  return std::getenv("WIESEL_TEST_ZMUSTR");
}

// The relay the service hands out.
struct Relay {
  Relay() {
    znet::Init();
    znet::p2p::TraversalServerConfig config;
    config.bind_address = "127.0.0.1";
    config.port =
        static_cast<uint16_t>(std::atoi(std::getenv("WIESEL_TEST_RELAY_PORT")));
    config.relay.id = "test";
    znet::p2p::RelayKeys::Parse(std::getenv("ZMUSTR_RELAY_KEYS"),
                                config.relay.keys);
    server = std::make_unique<znet::p2p::TraversalServer>(config);
    server->Start();
  }

  std::unique_ptr<znet::p2p::TraversalServer> server;
};

struct Online {
  explicit Online(DeviceKey key = DeviceKey::Create(), bool relay_only = false)
      : events(manager) {
    manager.Connect(
        {.service = {.endpoint = Service(), .game = "wiesel", .build = "mesh"},
         .relay_only = relay_only},
        key);
  }

  MatchmakingManager manager;
  Listener<MatchmakingManager, MatchmakingEvent> events;
};

// Both search and connect. The number keeps the tests apart.
bool Meet(Online& a, Online& b, double number) {
  for (Online* player : {&a, &b}) {
    if (!player->events.Wait(Type::kOnline)) {
      return false;
    }
    // at once, before the address is known
    player->manager.Find("duo", {{"map", number}}, "");
  }
  return a.events.Wait(Type::kMatchReady) && b.events.Wait(Type::kMatchReady);
}

bool Talk(Online& from, Online& to, const std::string& text) {
  if (!from.manager.Broadcast(ToBytes(text), {})) {
    return false;
  }
  auto message = to.events.Wait(Type::kMessage);
  return message && message->data == ToBytes(text) &&
         message->peer == from.manager.player();
}

}  // namespace

WIESEL_TEST(ServicePlayersConnectToEachOther) {
  if (Service() == nullptr) {
    return;
  }
  Relay relay;
  Online a;
  Online b;
  EXPECT_TRUE(Meet(a, b, 100));
  EXPECT_TRUE(a.manager.match()->players.size() == 2);
  EXPECT_TRUE(Talk(a, b, "hello") && Talk(b, a, "hi"));
  // the relay stood by and was not needed
  EXPECT_TRUE(relay.server->relay()->metrics().datagrams_relayed == 0);

  bool a_hosts = a.manager.match()->host == a.manager.player();
  Online& host = a_hosts ? a : b;
  Online& other = a_hosts ? b : a;
  host.manager.FinishMatch({{"won", true}});
  EXPECT_TRUE(other.events.Wait(Type::kMatchEnded)->reason == "finished");
  // the last words of a match
  EXPECT_TRUE(Talk(host, other, "good game"));
  other.manager.LeaveMatch();
  EXPECT_TRUE(host.events.Wait(Type::kPeerLost).has_value());
  EXPECT_TRUE(other.manager.match() == nullptr);
  // and right into the next one
  host.manager.Find("duo", {{"map", 101.0}}, "");
  other.manager.Find("duo", {{"map", 101.0}}, "");
  EXPECT_TRUE(host.events.Wait(Type::kMatchReady).has_value());
  EXPECT_TRUE(other.events.Wait(Type::kMatchReady).has_value());
  EXPECT_TRUE(Talk(a, b, "again"));
}

WIESEL_TEST(ServicePlayerComesBackAfterACrash) {
  if (Service() == nullptr) {
    return;
  }
  Relay relay;
  DeviceKey key = DeviceKey::Create();
  Online a;
  auto b = std::make_unique<Online>(key);
  EXPECT_TRUE(Meet(a, *b, 200));
  std::string match = a.manager.match()->id;
  b = nullptr;
  EXPECT_TRUE(a.events.Wait(Type::kPeerLost).has_value());
  b = std::make_unique<Online>(key);
  auto matched = b->events.Wait(Type::kMatched);
  EXPECT_TRUE(matched && matched->resumed && matched->match_id == match);
  EXPECT_TRUE(b->events.Wait(Type::kMatchReady).has_value());
  EXPECT_TRUE(a.events.Wait(Type::kPeerConnected).has_value());
  EXPECT_TRUE(Talk(a, *b, "welcome back") && Talk(*b, a, "thanks"));
}

// Unlike after a crash. The way a game ends, see Engine::CleanupEngine.
WIESEL_TEST(ServiceForgetsAPlayerWhoQuits) {
  if (Service() == nullptr) {
    return;
  }
  Relay relay;
  DeviceKey key = DeviceKey::Create();
  Online a;
  auto b = std::make_unique<Online>(key);
  EXPECT_TRUE(Meet(a, *b, 210));
  auto quit = std::chrono::steady_clock::now();
  b->manager.Disconnect();
  b = nullptr;
  EXPECT_TRUE(std::chrono::steady_clock::now() - quit <
              std::chrono::milliseconds(500));
  b = std::make_unique<Online>(key);
  auto online = b->events.Wait(Type::kOnline);
  EXPECT_TRUE(online && !online->match);
  // free for the next one, without leaving anything first
  Online c;
  EXPECT_TRUE(c.events.Wait(Type::kOnline).has_value());
  b->manager.Find("duo", {{"map", 211.0}}, "");
  c.manager.Find("duo", {{"map", 211.0}}, "");
  EXPECT_TRUE(b->events.Wait(Type::kMatchReady).has_value());
}

// A search that has only just been asked for, and a lobby.
WIESEL_TEST(ServiceForgetsSearchAndLobbyOfAPlayerWhoQuits) {
  if (Service() == nullptr) {
    return;
  }
  DeviceKey key = DeviceKey::Create();
  auto player = std::make_unique<Online>(key);
  EXPECT_TRUE(player->events.Wait(Type::kOnline).has_value());
  player->manager.CreateLobby({}, "", 2);
  EXPECT_TRUE(player->events.Wait(Type::kLobby).has_value());
  player->manager.Find("duo", {{"map", 220.0}}, "");
  player->manager.Disconnect();
  player = nullptr;
  player = std::make_unique<Online>(key);
  auto online = player->events.Wait(Type::kOnline);
  EXPECT_TRUE(online && !online->lobby && online->queue.empty());
}

// The relay goes away for a moment and forgets everybody.
WIESEL_TEST(ServiceRepairsALostConnection) {
  if (Service() == nullptr) {
    return;
  }
  auto relay = std::make_unique<Relay>();
  Online a(DeviceKey::Create(), true);
  Online b(DeviceKey::Create(), true);
  EXPECT_TRUE(Meet(a, b, 300));
  EXPECT_TRUE(Talk(a, b, "through the relay"));
  EXPECT_TRUE(relay->server->relay()->metrics().datagrams_relayed > 0);
  relay = nullptr;
  relay = std::make_unique<Relay>();
  EXPECT_TRUE(
      a.events.Wait(Type::kPeerLost, std::chrono::seconds(15)).has_value());
  EXPECT_TRUE(b.events.Wait(Type::kPeerLost).has_value());
  EXPECT_TRUE(a.events.Wait(Type::kPeerConnected, std::chrono::seconds(12))
                  .has_value());
  EXPECT_TRUE(b.events.Wait(Type::kPeerConnected).has_value());
  EXPECT_TRUE(Talk(a, b, "repaired") && Talk(b, a, "indeed"));
}

WIESEL_TEST(ServiceSearchesAgainWhenTheyCannotConnect) {
  if (Service() == nullptr) {
    return;
  }
  // both want the relay, and there is none
  Online a(DeviceKey::Create(), true);
  Online b(DeviceKey::Create(), true);
  EXPECT_TRUE(!Meet(a, b, 400));
  EXPECT_TRUE(std::ranges::count(a.events.skipped, Type::kMatchEnded) == 1);
  EXPECT_TRUE(std::ranges::count(a.events.skipped, Type::kSearching) == 2);
  EXPECT_TRUE(a.manager.match() == nullptr);
}

// The service hears about it when it is back.
WIESEL_TEST(ServiceDoesNotBringBackAMatchThatWasLeft) {
  const char* restart = std::getenv("WIESEL_TEST_RESTART");
  if (restart == nullptr) {
    return;
  }
  Relay relay;
  Online a;
  Online b;
  EXPECT_TRUE(Meet(a, b, 500));
  std::ofstream(restart) << "now";
  EXPECT_TRUE(a.events.Wait(Type::kOffline).has_value());
  // the players do not need the service for this
  EXPECT_TRUE(Talk(a, b, "still here"));
  a.manager.LeaveMatch();
  EXPECT_TRUE(
      a.events.Wait(Type::kOnline, std::chrono::seconds(20)).has_value());
  EXPECT_TRUE(!a.events.Wait(Type::kMatched, std::chrono::milliseconds(800)));
  EXPECT_TRUE(a.manager.match() == nullptr);
  // free for the next one
  Online c;
  EXPECT_TRUE(c.events.Wait(Type::kOnline).has_value());
  a.manager.Find("duo", {{"map", 501.0}}, "");
  c.manager.Find("duo", {{"map", 501.0}}, "");
  EXPECT_TRUE(a.events.Wait(Type::kMatchReady).has_value());
  EXPECT_TRUE(Talk(a, c, "next"));
}
