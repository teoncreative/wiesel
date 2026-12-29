//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

// The tests at the end need a running zmustr and pass without one. Run them
// with tests/matchmaking.sh.

#include <openssl/bio.h>

#include <deque>
#include <fstream>

#include "networking/w_matchmaking.h"
#include "w_test.h"

using namespace wiesel;
using Type = MatchmakingEvent::Type;

namespace {

std::optional<MatchmakingEvent> Parse(const char* text) {
  return ParseMatchmakingMessage(nlohmann::json::parse(text));
}

const char* Service() {
  return std::getenv("WIESEL_TEST_ZMUSTR");
}

struct Player {
  explicit Player(DeviceKey key = DeviceKey::Create(),
                  const std::string& game = "wiesel") {
    client.Connect({.endpoint = Service(), .game = game, .build = "test 1"},
                   key);
  }

  // The next event of a type, skipping others. Empty after a while.
  std::optional<MatchmakingEvent> Wait(
      Type type, std::chrono::milliseconds patience = std::chrono::seconds(8)) {
    auto deadline = std::chrono::steady_clock::now() + patience;
    while (std::chrono::steady_clock::now() < deadline) {
      for (MatchmakingEvent& event : client.Poll()) {
        events.push_back(std::move(event));
      }
      while (!events.empty()) {
        MatchmakingEvent event = std::move(events.front());
        events.pop_front();
        if (event.type == type) {
          return event;
        }
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
    return std::nullopt;
  }

  bool Arrive() {
    auto online = Wait(Type::kOnline);
    if (!online) {
      return false;
    }
    id = online->player;
    client.SendGathering({.candidates = {{false, "192.0.2.1:4000"}}});
    return true;
  }

  MatchmakingClient client;
  std::deque<MatchmakingEvent> events;
  std::string id;
};

}  // namespace

// RFC 8032, section 7.1, test 2
WIESEL_TEST(DeviceKeysSignLikeTheStandard) {
  auto key = DeviceKey::Load("TM0Imyj_ltqdtsNG7BFOD1uKMZ81q6Yk2oz27U-4pvs\n");
  EXPECT_TRUE(key.has_value());
  EXPECT_TRUE(key->PublicKey() ==
              "PUAXw-hDiVqStwqnTRt-vJyYLM8uxJaMwM1V8Sr0Zgw");
  EXPECT_TRUE(key->Sign("\x72") ==
              "kqAJqfDUyrhyDoILX2QlQKKye1QWUD-Ps3YiI-vbado"
              "IWsHkPhWZbkWPNhPQ8R2MOHsurrQwKu6wDSkWErsMAA");
}

WIESEL_TEST(DeviceKeysAreSavedAndLoaded) {
  DeviceKey key = DeviceKey::Create();
  auto loaded = DeviceKey::Load(key.Save());
  EXPECT_TRUE(loaded && loaded->PublicKey() == key.PublicKey());
  EXPECT_TRUE(DeviceKey::Create().PublicKey() != key.PublicKey());
  // The last one is nothing but zeros, which players of a version had alike.
  const std::string zeros(43, 'A');
  for (const std::string& broken :
       {std::string(), std::string("x"), std::string("abcd"),
        std::string("not base64 at all!"), zeros}) {
    EXPECT_TRUE(!DeviceKey::Load(broken));
  }
}

WIESEL_TEST(MatchedMessageIsRead) {
  auto event = Parse(R"({"type":"matched","match":"m1","queue":"coop",
    "host":"p1","seed":2147483647,"attributes":{"map":2,"hard":true,"mode":"x"},
    "players":[{"player":"p1","team":0,"data":"volt"},
               {"player":"p2","team":1,"data":""}],
    "offers":[{"peer":"p2","punch_id":"9f2c41d07be3a856","initiator":true,
      "nat":"address_dependent",
      "candidates":[{"kind":"reflexive","address":"198.51.100.7:4000"},
                    {"kind":"host","address":"[2001:db8::1]:4000"}],
      "relay":{"address":"203.0.113.1:5002","token":"AQMw_-8"}},
     {"peer":"p3","punch_id":"1","initiator":false,"nat":"new kind",
      "candidates":[],"relay":null}],"more":"later"})");
  EXPECT_TRUE(event && event->type == Type::kMatched &&
              event->match_id == "m1");
  const MatchInfo& match = *event->match;
  EXPECT_TRUE(match.host == "p1" && match.seed == 2147483647);
  EXPECT_TRUE(std::get<double>(match.attributes.at("map")) == 2);
  EXPECT_TRUE(std::get<bool>(match.attributes.at("hard")));
  EXPECT_TRUE(match.players[0].data == "volt" && match.players[1].team == 1);
  const PeerOffer& offer = event->offers[0];
  EXPECT_TRUE(offer.punch_id == 0x9f2c41d07be3a856 && offer.initiator);
  EXPECT_TRUE(offer.nat == PeerNat::kAddressDependent);
  EXPECT_TRUE(offer.candidates[0].reflexive && !offer.candidates[1].reflexive);
  EXPECT_TRUE(offer.relay_address == "203.0.113.1:5002");
  EXPECT_TRUE((offer.relay_token ==
               std::vector<uint8_t>{0x01, 0x03, 0x30, 0xFF, 0xEF}));
  EXPECT_TRUE(event->offers[1].relay_address.empty());
  EXPECT_TRUE(event->offers[1].nat == PeerNat::kUnknown);
}

WIESEL_TEST(WelcomeSaysWhatThePlayerWasDoing) {
  auto event = Parse(R"({"type":"welcome","player":"p1","reflectors":[]})");
  EXPECT_TRUE(event && event->type == Type::kOnline);
  EXPECT_TRUE(event->queue.empty() && !event->lobby && !event->match);
  event = Parse(R"({"type":"welcome","player":"p1","reflectors":["1.2.3.4:5"],
    "searching":"coop","lobby":{"code":"ABCD","owner":"p1","max_players":4,
    "attributes":{},"members":[{"player":"p1","data":"d"}],"searching":true}})");
  EXPECT_TRUE(event && event->queue == "coop" && event->reflectors.size() == 1);
  EXPECT_TRUE(event->lobby->code == "ABCD" && event->lobby->searching);
  EXPECT_TRUE(event->lobby->members[0].data == "d");
}

WIESEL_TEST(BrokenMessagesAreIgnored) {
  for (const char* text :
       {"{}", "[]", "3", R"({"type":7})", R"({"type":"unheard of"})",
        R"({"type":"searching"})", R"({"type":"matched","match":"m"})",
        R"({"type":"offers","match":"m","offers":[{"peer":"p",
            "punch_id":"xyz","initiator":true,"candidates":[]}]})",
        R"({"type":"match_ended","match":1,"reason":"left"})"}) {
    EXPECT_TRUE(!Parse(text));
  }
}

WIESEL_TEST(QuittingDoesNotWaitForADeadService) {
  // listens, but never says a word
  std::unique_ptr<BIO, decltype(&BIO_free_all)> silent(
      BIO_new_accept("127.0.0.1:0"), &BIO_free_all);
  BIO_do_accept(silent.get());
  std::string port = BIO_get_accept_port(silent.get());
  std::chrono::steady_clock::time_point quit;
  {
    MatchmakingClient client;
    client.Connect({.endpoint = "http://127.0.0.1:" + port, .game = "g"},
                   DeviceKey::Create());
    client.Find("duo", {}, "");
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    // still waiting for the login, so nothing but the refused search
    auto events = client.Poll();
    EXPECT_TRUE(events.size() == 1 && events[0].type == Type::kRefused);
    EXPECT_TRUE(events[0].request == "find" && events[0].reason == "offline");
    quit = std::chrono::steady_clock::now();
  }
  EXPECT_TRUE(std::chrono::steady_clock::now() - quit <
              std::chrono::milliseconds(500));
}

WIESEL_TEST(ServiceMatchesTwoPlayers) {
  if (Service() == nullptr) {
    return;
  }
  Player a;
  Player b;
  EXPECT_TRUE(a.Arrive() && b.Arrive() && a.id != b.id);
  a.client.Find("duo", {{"map", 2.0}}, "volt");
  EXPECT_TRUE(a.Wait(Type::kSearching)->queue == "duo");
  b.client.Find("duo", {{"map", 2.0}}, "\xC3\xBC \xFF broken");
  auto at_a = a.Wait(Type::kMatched);
  auto at_b = b.Wait(Type::kMatched);
  EXPECT_TRUE(at_a && at_b && at_a->match_id == at_b->match_id);
  EXPECT_TRUE(at_a->match->seed == at_b->match->seed);
  EXPECT_TRUE(at_a->match->players.size() == 2);
  EXPECT_TRUE(at_a->offers.at(0).peer == b.id);
  EXPECT_TRUE(at_a->offers.at(0).punch_id == at_b->offers.at(0).punch_id);
  EXPECT_TRUE(at_a->offers.at(0).initiator != at_b->offers.at(0).initiator);
  EXPECT_TRUE(at_a->offers.at(0).candidates.at(0).address == "192.0.2.1:4000");
  Player& host = at_a->match->host == a.id ? a : b;
  Player& other = at_a->match->host == a.id ? b : a;
  other.client.FinishMatch(at_a->match_id, {});
  EXPECT_TRUE(other.Wait(Type::kRefused)->reason == "not_host");
  host.client.FinishMatch(at_a->match_id, {{"waves", 12}});
  EXPECT_TRUE(other.Wait(Type::kMatchEnded)->reason == "finished");
}

WIESEL_TEST(ServiceHearsWhatCameBeforeADisconnect) {
  if (Service() == nullptr) {
    return;
  }
  DeviceKey key = DeviceKey::Create();
  Player a(key);
  Player b;
  EXPECT_TRUE(a.Arrive() && b.Arrive());
  a.client.Find("duo", {{"map", 3.0}}, "");
  b.client.Find("duo", {{"map", 3.0}}, "");
  EXPECT_TRUE(a.Wait(Type::kMatched) && b.Wait(Type::kMatched));
  a.client.LeaveMatch();
  auto asked = std::chrono::steady_clock::now();
  a.client.Disconnect();
  EXPECT_TRUE(std::chrono::steady_clock::now() - asked <
              std::chrono::milliseconds(20));
  std::this_thread::sleep_for(std::chrono::milliseconds(300));
  Player again(key);
  auto online = again.Wait(Type::kOnline);
  EXPECT_TRUE(online && !online->match);
}

WIESEL_TEST(ServiceKeepsLobbies) {
  if (Service() == nullptr) {
    return;
  }
  Player a;
  Player b;
  EXPECT_TRUE(a.Arrive() && b.Arrive());
  a.client.CreateLobby({{"map", 1.0}}, "volt", 3);
  auto lobby = a.Wait(Type::kLobby);
  EXPECT_TRUE(lobby && lobby->lobby->owner == a.id);
  EXPECT_TRUE(lobby->lobby->max_players == 3);
  b.client.JoinLobby("NOPE", "");
  EXPECT_TRUE(b.Wait(Type::kRefused)->reason == "no_such_lobby");
  b.client.JoinLobby(lobby->lobby->code, "hex");
  EXPECT_TRUE(b.Wait(Type::kLobby)->lobby->members.size() == 2);
  EXPECT_TRUE(a.Wait(Type::kLobby)->lobby->members.at(1).data == "hex");
  b.client.StartLobby();
  EXPECT_TRUE(b.Wait(Type::kRefused)->reason == "not_owner");
  a.client.StartLobby();
  EXPECT_TRUE(a.Wait(Type::kMatched)->match->queue.empty());
  EXPECT_TRUE(b.Wait(Type::kMatched).has_value());
}

WIESEL_TEST(ServiceRefusesForGood) {
  if (Service() == nullptr) {
    return;
  }
  Player lost(DeviceKey::Create(), "no such game");
  auto offline = lost.Wait(Type::kOffline);
  EXPECT_TRUE(offline && offline->final && offline->reason == "unknown_game");

  // the same player twice: the newer one stays
  DeviceKey key = DeviceKey::Create();
  Player first(key);
  EXPECT_TRUE(first.Arrive());
  Player second(key);
  EXPECT_TRUE(second.Arrive() && second.id == first.id);
  offline = first.Wait(Type::kOffline);
  EXPECT_TRUE(offline && offline->final && offline->reason == "replaced");
  EXPECT_TRUE(!first.client.is_online() && second.client.is_online());
}

// More requests at once than the service takes from anybody.
WIESEL_TEST(ServiceIsNotFlooded) {
  if (Service() == nullptr) {
    return;
  }
  Player a;
  EXPECT_TRUE(a.Arrive());
  for (int i = 0; i < 45; i++) {
    a.client.SetData("nothing to set it on");
  }
  int refused = 0;
  while (refused < 45) {
    auto event = a.Wait(Type::kRefused);
    EXPECT_TRUE(event && event->reason == "not_in_lobby");
    refused++;
  }
  EXPECT_TRUE(a.client.is_online());
}

// The script restarts the service when the file appears.
WIESEL_TEST(ServiceRestartKeepsTheLobby) {
  const char* restart = std::getenv("WIESEL_TEST_RESTART");
  if (restart == nullptr) {
    return;
  }
  Player a;
  EXPECT_TRUE(a.Arrive());
  a.client.CreateLobby({}, "", 0);
  std::string code = a.Wait(Type::kLobby)->lobby->code;
  std::ofstream(restart) << "now";
  auto offline = a.Wait(Type::kOffline);
  EXPECT_TRUE(offline && !offline->final);
  auto online = a.Wait(Type::kOnline, std::chrono::seconds(20));
  EXPECT_TRUE(online && online->player == a.id);
  EXPECT_TRUE(online->lobby && online->lobby->code == code);
}
