//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "networking/w_matchmaking.h"

#include <openssl/evp.h>

#include <charconv>
#include <condition_variable>
#include <deque>

#include "networking/w_web_client.h"
#include "util/w_logger.h"
#include "util/w_random.h"

namespace wiesel {

namespace {

using json = nlohmann::json;
using Clock = std::chrono::steady_clock;
using std::chrono::milliseconds;
using std::chrono::seconds;

constexpr int kProtocol = 1;
constexpr seconds kAnswerTimeout{10};
// the service pings every 10 seconds
constexpr seconds kSilentFor{25};
constexpr milliseconds kReceiveTick{15};
constexpr milliseconds kFirstRetry{1000};
constexpr milliseconds kLongestRetry{30000};
constexpr seconds kLeaveTimeout{2};
// stays below what the service puts up with
constexpr double kMessagesPerSecond = 4;
constexpr double kMessageBurst = 20;
constexpr size_t kMaxBuild = 64;

std::string ToBase64Url(const uint8_t* data, size_t size) {
  std::string out(4 * ((size + 2) / 3), '\0');
  EVP_EncodeBlock(reinterpret_cast<unsigned char*>(out.data()), data,
                  static_cast<int>(size));
  std::ranges::replace(out, '+', '-');
  std::ranges::replace(out, '/', '_');
  while (out.ends_with('=')) {
    out.pop_back();
  }
  return out;
}

std::optional<std::vector<uint8_t>> FromBase64Url(std::string text) {
  if (text.empty() || text.size() % 4 == 1) {
    return std::nullopt;
  }
  std::ranges::replace(text, '-', '+');
  std::ranges::replace(text, '_', '/');
  size_t padding = (4 - text.size() % 4) % 4;
  text.append(padding, '=');
  std::vector<uint8_t> out(text.size() / 4 * 3);
  int size = EVP_DecodeBlock(
      out.data(), reinterpret_cast<const unsigned char*>(text.data()),
      static_cast<int>(text.size()));
  if (size < 0) {
    return std::nullopt;
  }
  // it counts the padding as bytes
  out.resize(static_cast<size_t>(size) - padding);
  return out;
}

json ToJson(const MatchAttributes& attributes) {
  json out = json::object();
  for (const auto& [name, value] : attributes) {
    std::visit([&](const auto& v) { out[name] = v; }, value);
  }
  return out;
}

MatchAttributes ReadAttributes(const json& from) {
  MatchAttributes out;
  for (const auto& [name, value] : from.items()) {
    if (value.is_boolean()) {
      out[name] = value.get<bool>();
    } else if (value.is_number()) {
      out[name] = value.get<double>();
    } else if (value.is_string()) {
      out[name] = value.get<std::string>();
    }
  }
  return out;
}

std::vector<MatchPlayer> ReadPlayers(const json& from) {
  std::vector<MatchPlayer> out;
  for (const json& player : from) {
    out.push_back({.id = player.at("player"),
                   .team = player.value("team", 0),
                   .data = player.value("data", "")});
  }
  return out;
}

MatchInfo ReadMatch(const json& from) {
  return {.id = from.at("match"),
          .queue = from.at("queue"),
          .host = from.at("host"),
          .seed = from.at("seed"),
          .attributes = ReadAttributes(from.at("attributes")),
          .players = ReadPlayers(from.at("players"))};
}

LobbyInfo ReadLobby(const json& from) {
  return {.code = from.at("code"),
          .owner = from.at("owner"),
          .max_players = from.at("max_players"),
          .attributes = ReadAttributes(from.at("attributes")),
          .members = ReadPlayers(from.at("members")),
          .searching = from.at("searching")};
}

constexpr std::array<const char*, 3> kNatNames{
    "unknown", "endpoint_independent", "address_dependent"};
constexpr std::array<const char*, 3> kPathNames{"direct", "relayed", "failed"};

PeerNat ReadNat(const std::string& name) {
  auto it = std::ranges::find(kNatNames, name);
  return it == kNatNames.end() ? PeerNat::kUnknown
                               : static_cast<PeerNat>(it - kNatNames.begin());
}

std::vector<PeerOffer> ReadOffers(const json& from) {
  std::vector<PeerOffer> out;
  for (const json& offer : from) {
    PeerOffer& read = out.emplace_back();
    read.peer = offer.at("peer");
    std::string punch_id = offer.at("punch_id");
    auto [end, error] = std::from_chars(
        punch_id.data(), punch_id.data() + punch_id.size(), read.punch_id, 16);
    if (error != std::errc() || end != punch_id.data() + punch_id.size()) {
      throw std::invalid_argument("punch_id");
    }
    read.initiator = offer.at("initiator");
    read.nat = ReadNat(offer.value("nat", ""));
    for (const json& candidate : offer.at("candidates")) {
      read.candidates.push_back(
          {.reflexive = candidate.at("kind") == "reflexive",
           .address = candidate.at("address")});
    }
    if (auto relay = offer.find("relay");
        relay != offer.end() && relay->is_object()) {
      if (auto token = FromBase64Url(relay->at("token"))) {
        read.relay_address = relay->at("address");
        read.relay_token = std::move(*token);
      }
    }
  }
  return out;
}

MatchmakingEvent ReadEvent(const json& from) {
  using Type = MatchmakingEvent::Type;
  std::string type = from.at("type");
  MatchmakingEvent out;
  if (type == "welcome") {
    out.type = Type::kOnline;
    out.player = from.at("player");
    out.reflectors = from.at("reflectors").get<std::vector<std::string>>();
    out.queue = from.value("searching", "");
    if (from.contains("lobby")) {
      out.lobby = ReadLobby(from["lobby"]);
    }
    if (from.contains("match")) {
      out.match = ReadMatch(from["match"]);
    }
  } else if (type == "searching") {
    out.type = Type::kSearching;
    out.queue = from.at("queue");
  } else if (type == "search_ended") {
    out.type = Type::kSearchEnded;
    out.reason = from.at("reason");
  } else if (type == "matched") {
    out.type = Type::kMatched;
    out.match = ReadMatch(from);
    out.match_id = out.match->id;
    out.offers = ReadOffers(from.at("offers"));
  } else if (type == "offers") {
    out.type = Type::kOffers;
    out.match_id = from.at("match");
    out.offers = ReadOffers(from.at("offers"));
  } else if (type == "match_ended") {
    out.type = Type::kMatchEnded;
    out.match_id = from.at("match");
    out.reason = from.at("reason");
  } else if (type == "lobby") {
    out.type = Type::kLobby;
    out.lobby = ReadLobby(from);
  } else if (type == "lobby_ended") {
    out.type = Type::kLobbyEnded;
    out.reason = from.at("reason");
  } else {
    throw std::invalid_argument(type);
  }
  return out;
}

using KeyPointer = std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>;

KeyPointer OpenKey(const std::array<uint8_t, 32>& seed) {
  return {EVP_PKEY_new_raw_private_key(EVP_PKEY_ED25519, nullptr, seed.data(),
                                       seed.size()),
          &EVP_PKEY_free};
}

}  // namespace

std::optional<MatchmakingEvent> ParseMatchmakingMessage(const json& message) {
  try {
    return ReadEvent(message);
  } catch (const std::exception&) {
    return std::nullopt;
  }
}

DeviceKey DeviceKey::Create() {
  DeviceKey key;
  FillRandom(key.seed_);
  return key;
}

std::optional<DeviceKey> DeviceKey::Load(std::string_view saved) {
  while (!saved.empty() && std::isspace(static_cast<uint8_t>(saved.back()))) {
    saved.remove_suffix(1);
  }
  auto bytes = FromBase64Url(std::string(saved));
  DeviceKey key;
  if (!bytes || bytes->size() != key.seed_.size()) {
    return std::nullopt;
  }
  // Saved by versions that did not notice when there were no random numbers.
  // Everybody with it would be the same player.
  if (std::ranges::all_of(*bytes, [](auto byte) { return byte == 0; })) {
    return std::nullopt;
  }
  std::ranges::copy(*bytes, key.seed_.begin());
  return key;
}

std::string DeviceKey::Save() const {
  return ToBase64Url(seed_.data(), seed_.size());
}

std::string DeviceKey::PublicKey() const {
  std::array<uint8_t, 32> out{};
  size_t size = out.size();
  EVP_PKEY_get_raw_public_key(OpenKey(seed_).get(), out.data(), &size);
  return ToBase64Url(out.data(), size);
}

std::string DeviceKey::Sign(std::string_view message) const {
  KeyPointer key = OpenKey(seed_);
  std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> context(
      EVP_MD_CTX_new(), &EVP_MD_CTX_free);
  std::array<uint8_t, 64> out{};
  size_t size = out.size();
  EVP_DigestSignInit(context.get(), nullptr, nullptr, nullptr, key.get());
  EVP_DigestSign(context.get(), out.data(), &size,
                 reinterpret_cast<const unsigned char*>(message.data()),
                 message.size());
  return ToBase64Url(out.data(), size);
}

// One connection to the service and the thread that keeps it. The thread owns
// a share of this, so nobody has to wait for it.
struct MatchmakingClient::Link {
  struct Ending {
    std::string reason;
    bool final = false;
    std::optional<milliseconds> retry_after;
  };

  struct Outgoing {
    std::string type;
    json message;
  };

  void Run() {
    int failures = 0;
    std::string told;
    while (!stopping) {
      Ending ending = Session();
      bool was_online = online.exchange(false);
      DropRequests();
      if (stopping) {
        break;
      }
      failures = was_online ? 0 : failures + 1;
      // once per reason, not for every attempt
      if (was_online || ending.final || told != ending.reason) {
        told = ending.reason;
        LOG_WARN("Matchmaking: offline, {}{}", ending.reason,
                 ending.final ? "" : ", trying again");
        Tell({.type = MatchmakingEvent::Type::kOffline,
              .reason = ending.reason,
              .final = ending.final});
      }
      if (ending.final) {
        break;
      }
      std::unique_lock lock(mutex);
      wake.wait_for(lock, ending.retry_after.value_or(RetryDelay(failures)),
                    [this] { return stopping.load(); });
    }
    std::scoped_lock lock(mutex);
    finished = true;
    wake.notify_all();
  }

  // Doubles, and spreads clients that lost the service at the same moment.
  static milliseconds RetryDelay(int failures) {
    milliseconds delay = std::min(
        kFirstRetry * (1 << std::clamp(failures, 0, 5)), kLongestRetry);
    uint8_t random = 0;
    FillRandom({&random, 1});
    return delay / 2 + delay * random / 512;
  }

  // Until the connection ends, and why it did.
  Ending Session() {
    if (token.empty() || std::time(nullptr) + 60 > token_expires) {
      if (auto failed = LogIn()) {
        return *failed;
      }
    }
    WebSocket socket;
    std::string error;
    // http becomes ws and https becomes wss
    if (!socket.Connect("ws" + config.endpoint.substr(4) + "/v1/connect",
                        kAnswerTimeout, error, &canceled)) {
      return {.reason = error};
    }
    socket.Send(json{{"type", "hello"},
                     {"token", token},
                     {"protocol", kProtocol},
                     {"build", config.build}}
                    .dump());
    Clock::time_point welcome_by = Clock::now() + kAnswerTimeout;
    double allowance = kMessageBurst;
    Clock::time_point refilled = Clock::now();
    std::optional<Clock::time_point> leave_by;
    while (true) {
      if (stopping) {
        // What was asked for before still has to arrive, such as giving up the
        // place in a match. Only an answer tells that it did.
        if (!leave_by) {
          leave_by = Clock::now() + kLeaveTimeout;
        }
        if (!online || !HasOpenRequests() || Clock::now() > *leave_by) {
          return {.reason = "stopped"};
        }
      }
      std::string text;
      WebSocket::Status status = socket.Receive(text, kReceiveTick);
      if (status == WebSocket::Status::kClosed) {
        return {.reason = "connection lost"};
      }
      if (status == WebSocket::Status::kMessage) {
        if (auto ending = Handle(text)) {
          return *ending;
        }
      }
      Clock::time_point now = Clock::now();
      if (!online) {
        if (now > welcome_by) {
          return {.reason = "no answer in time"};
        }
        continue;
      }
      if (now - socket.last_heard() > kSilentFor) {
        return {.reason = "connection lost"};
      }
      allowance = std::min(
          kMessageBurst,
          allowance +
              kMessagesPerSecond *
                  std::chrono::duration<double>(now - refilled).count());
      refilled = now;
      while (allowance >= 1) {
        std::optional<Outgoing> next = NextRequest();
        if (!next) {
          break;
        }
        allowance -= 1;
        waiting[++last_id] = next->type;
        next->message["type"] = next->type;
        next->message["id"] = last_id;
        socket.Send(
            next->message.dump(-1, ' ', false, json::error_handler_t::replace));
      }
    }
  }

  std::optional<Ending> LogIn() {
    json challenge;
    if (auto failed =
            Post("/v1/auth/challenge", {{"game", config.game}}, challenge)) {
      return failed;
    }
    std::string text = challenge.value("challenge", "");
    json session;
    if (auto failed = Post("/v1/auth/login",
                           {{"game", config.game},
                            {"provider", "device"},
                            {"challenge", text},
                            {"public_key", key.PublicKey()},
                            {"signature", key.Sign("zmustr login\n" + text)}},
                           session)) {
      return failed;
    }
    token = session.value("token", "");
    token_expires = session.value("expires", int64_t{0});
    if (token.empty()) {
      return Ending{.reason = "not a usable answer"};
    }
    return std::nullopt;
  }

  std::optional<Ending> Post(const std::string& path, const json& body,
                             json& answer) {
    std::string error;
    auto response = HttpPostJson(config.endpoint + path, body.dump(),
                                 kAnswerTimeout, error, &canceled);
    if (!response) {
      return Ending{.reason = error};
    }
    answer = json::parse(response->body, nullptr, false);
    if (!answer.is_object()) {
      answer = json::object();
    }
    if (response->status == 200) {
      return std::nullopt;
    }
    if (response->status == 404) {
      return Ending{.reason = "unknown_game", .final = true};
    }
    auto code = answer.find("code");
    return Refusal(code != answer.end() && code->is_string()
                       ? code->get<std::string>()
                       : "http " + std::to_string(response->status));
  }

  Ending Refusal(const std::string& code) {
    Ending ending{.reason = code};
    ending.final = code == "banned" || code == "bad_protocol";
    if (code == "bad_token") {
      token.clear();
    } else if (code == "too_fast") {
      ending.retry_after = kLongestRetry;
    }
    return ending;
  }

  std::optional<Ending> Handle(const std::string& text) {
    json message = json::parse(text, nullptr, false);
    if (!message.is_object()) {
      return std::nullopt;
    }
    try {
      std::string type = message.value("type", "");
      if (type == "ok" || type == "error") {
        auto id = message.find("id");
        std::string request;
        if (id != message.end() && id->is_number_integer()) {
          if (auto it = waiting.find(id->get<uint32_t>());
              it != waiting.end()) {
            request = std::exchange(it->second, {});
            waiting.erase(it);
          }
        }
        if (type == "error") {
          std::string code = message.value("code", "");
          if (!online || request.empty()) {
            return Refusal(code);
          }
          TellRefused(request, code);
        }
        return std::nullopt;
      }
      if (type == "closed") {
        return Ending{.reason = message.value("reason", ""), .final = true};
      }
      if (type == "reconnect") {
        return Ending{
            .reason = "the service restarts",
            .retry_after = milliseconds(message.value("after_ms", 0))};
      }
    } catch (const json::exception&) {
      return std::nullopt;
    }
    auto event = ParseMatchmakingMessage(message);
    if (!event) {
      return std::nullopt;
    }
    if (event->type == MatchmakingEvent::Type::kOnline) {
      LOG_INFO("Matchmaking: online as {}", event->player);
      online = true;
    }
    Tell(std::move(*event));
    return std::nullopt;
  }

  // Not sent or not answered yet.
  bool HasOpenRequests() {
    std::scoped_lock lock(mutex);
    return !outbox.empty() || !waiting.empty();
  }

  std::optional<Outgoing> NextRequest() {
    std::scoped_lock lock(mutex);
    if (outbox.empty()) {
      return std::nullopt;
    }
    Outgoing next = std::move(outbox.front());
    outbox.pop_front();
    return next;
  }

  void DropRequests() {
    for (const auto& [id, request] : std::exchange(waiting, {})) {
      TellRefused(request, "offline");
    }
    while (auto next = NextRequest()) {
      TellRefused(next->type, "offline");
    }
  }

  void Tell(MatchmakingEvent event) {
    std::scoped_lock lock(mutex);
    inbox.push_back(std::move(event));
  }

  void TellRefused(const std::string& request, const std::string& reason) {
    Tell({.type = MatchmakingEvent::Type::kRefused,
          .reason = reason,
          .request = request});
  }

  MatchmakingConfig config;
  DeviceKey key;

  std::atomic<bool> stopping{false};
  // Whatever waits for the network gives up at once.
  std::atomic<bool> canceled{false};
  std::atomic<bool> online{false};

  std::mutex mutex;
  std::condition_variable wake;
  bool finished = false;
  std::deque<Outgoing> outbox;
  std::vector<MatchmakingEvent> inbox;

  // the thread's own
  std::string token;
  int64_t token_expires = 0;
  uint32_t last_id = 0;
  std::map<uint32_t, std::string> waiting;
};

MatchmakingClient::~MatchmakingClient() {
  Disconnect();
  Clock::time_point deadline = Clock::now() + kLeaveTimeout;
  for (const auto& link : leaving_) {
    std::unique_lock lock(link->mutex);
    link->wake.wait_until(lock, deadline, [&] { return link->finished; });
    link->canceled = true;
  }
}

void MatchmakingClient::Connect(MatchmakingConfig config, DeviceKey key) {
  Disconnect();
  while (config.endpoint.ends_with('/')) {
    config.endpoint.pop_back();
  }
  // the service takes nothing else
  std::erase_if(config.build,
                [](unsigned char c) { return c <= ' ' || c > '~'; });
  config.build.resize(std::min(config.build.size(), kMaxBuild));

  auto link = std::make_shared<Link>();
  link->config = std::move(config);
  link->key = key;
  link_ = link;
  if (!link->config.endpoint.starts_with("http")) {
    link->finished = true;
    link->Tell({.type = MatchmakingEvent::Type::kOffline,
                .reason = "not a web address",
                .final = true});
    return;
  }
  std::thread([link] { link->Run(); }).detach();
}

void MatchmakingClient::Disconnect() {
  if (link_ == nullptr) {
    return;
  }
  {
    std::scoped_lock lock(link_->mutex);
    link_->stopping = true;
    // nothing to tell a service that is not there
    link_->canceled = !link_->online;
    link_->wake.notify_all();
  }
  leaving_.push_back(std::move(link_));
  link_ = nullptr;
}

bool MatchmakingClient::is_online() const {
  return link_ != nullptr && link_->online;
}

std::vector<MatchmakingEvent> MatchmakingClient::Poll() {
  std::erase_if(leaving_, [](const std::shared_ptr<Link>& link) {
    std::scoped_lock lock(link->mutex);
    return link->finished;
  });
  if (link_ == nullptr) {
    return {};
  }
  std::scoped_lock lock(link_->mutex);
  return std::exchange(link_->inbox, {});
}

void MatchmakingClient::Request(const char* type, json message) {
  if (link_ == nullptr) {
    return;
  }
  if (!link_->online) {
    link_->TellRefused(type, "offline");
    return;
  }
  std::scoped_lock lock(link_->mutex);
  link_->outbox.push_back({type, std::move(message)});
}

void MatchmakingClient::Find(const std::string& queue,
                             const MatchAttributes& attributes,
                             const std::string& data) {
  Request(
      "find",
      {{"queue", queue}, {"attributes", ToJson(attributes)}, {"data", data}});
}

void MatchmakingClient::CancelSearch() {
  Request("cancel");
}

void MatchmakingClient::CreateLobby(const MatchAttributes& attributes,
                                    const std::string& data, int max_players) {
  json message{{"attributes", ToJson(attributes)}, {"data", data}};
  if (max_players > 0) {
    message["max_players"] = max_players;
  }
  Request("create_lobby", std::move(message));
}

void MatchmakingClient::JoinLobby(const std::string& code,
                                  const std::string& data) {
  Request("join_lobby", {{"code", code}, {"data", data}});
}

void MatchmakingClient::LeaveLobby() {
  Request("leave_lobby");
}

void MatchmakingClient::SetLobby(const MatchAttributes& attributes) {
  Request("set_lobby", {{"attributes", ToJson(attributes)}});
}

void MatchmakingClient::SetData(const std::string& data) {
  Request("set_data", {{"data", data}});
}

void MatchmakingClient::Kick(const std::string& player) {
  Request("kick", {{"player", player}});
}

void MatchmakingClient::StartLobby() {
  Request("start_lobby");
}

void MatchmakingClient::SendGathering(const PeerGathering& gathering) {
  json candidates = json::array();
  for (const PeerCandidate& candidate : gathering.candidates) {
    candidates.push_back({{"kind", candidate.reflexive ? "reflexive" : "host"},
                          {"address", candidate.address}});
  }
  Request("gathered", {{"candidates", std::move(candidates)},
                       {"nat", kNatNames[static_cast<size_t>(gathering.nat)]},
                       {"region", gathering.region}});
}

void MatchmakingClient::Report(const std::string& match,
                               const std::string& peer, PeerPath path) {
  Request("report", {{"match", match},
                     {"peer", peer},
                     {"path", kPathNames[static_cast<size_t>(path)]}});
}

void MatchmakingClient::Rejoin(const std::string& match,
                               const std::vector<std::string>& peers) {
  Request("rejoin", {{"match", match}, {"peers", peers}});
}

void MatchmakingClient::LeaveMatch() {
  Request("leave_match");
}

void MatchmakingClient::FinishMatch(const std::string& match,
                                    const json& result) {
  Request("finish_match", {{"match", match}, {"result", result}});
}

}  // namespace wiesel
