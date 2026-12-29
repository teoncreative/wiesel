//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "networking/w_matchmaking_manager.h"

#include "util/w_logger.h"

namespace wiesel {

namespace {

using Type = MatchmakingEvent::Type;

// A router forgets a port nobody uses, some after 30 seconds. Asking again
// keeps it open while the player waits, and notices when it changed.
constexpr std::chrono::seconds kGatherInterval{20};
// Time for the news that a player left on purpose.
constexpr std::chrono::seconds kRepairDelay{3};
// Both sides notice. One of them asks for new offers, the other one only when
// that did not help.
constexpr std::chrono::seconds kRepairHeadStart{5};
constexpr std::chrono::seconds kRepairInterval{10};
constexpr int kMaxRepairs = 6;
// Minutes of traffic. Only a game that never receives gets here.
constexpr size_t kMaxMessages = 65536;

bool operator==(const PeerCandidate& a, const PeerCandidate& b) {
  return a.reflexive == b.reflexive && a.address == b.address;
}

bool SameGathering(const PeerGathering& a, const PeerGathering& b) {
  return a.nat == b.nat && a.region == b.region &&
         std::ranges::equal(
             a.candidates, b.candidates,
             [](const auto& x, const auto& y) { return x == y; });
}

}  // namespace

DeviceKey LoadDeviceKey(VirtualFileSystem& vfs, const std::string& profile) {
  std::string path = std::string(VirtualFileSystem::kUserMount) + "player" +
                     (profile.empty() ? "" : "-" + profile) + ".key";
  if (vfs.FileExists(path)) {
    std::vector<char> text = vfs.Open(path).AsChars();
    if (auto key = DeviceKey::Load({text.data(), text.size()})) {
      return *key;
    }
    LOG_ERROR("{} is broken, this machine becomes a new player", path);
  }
  DeviceKey key = DeviceKey::Create();
  if (!vfs.WriteUserFile(path, key.Save())) {
    LOG_WARN("Cannot write {}, this player is gone after the game", path);
  }
  return key;
}

void MatchmakingManager::Connect(const OnlineConfig& config, DeviceKey key) {
  Disconnect();
  config_ = config;
  if (!mesh_.Start()) {
    events_.push_back(
        {.type = Type::kOffline, .reason = "no network", .final = true});
    return;
  }
  client_.Connect(config.service, key);
}

void MatchmakingManager::Disconnect() {
  if (match_ && !match_->over) {
    left_ = match_->info.id;
  }
  DropMatch();
  if (client_.is_online()) {
    // All of it, also what the service did a moment ago and is not known here.
    // It refuses the rest, which nobody hears about.
    client_.CancelSearch();
    client_.LeaveLobby();
    client_.LeaveMatch();
  }
  client_.Disconnect();
  mesh_.Stop();
  events_.clear();
  waiting_.clear();
  sent_.reset();
  gathering_ = false;
  player_.clear();
  lobby_.reset();
  searching_ = false;
  online_ = false;
  version_++;
}

void MatchmakingManager::Update(
    const std::function<void(const MatchmakingEvent&)>& tell) {
  for (MatchmakingEvent& event : Poll()) {
    if (event.type != Type::kMessage) {
      tell(event);
    } else if (messages_.size() < kMaxMessages) {
      messages_.push_back(std::move(event));
    } else {
      LOG_ERROR("Matchmaking: nobody takes the messages, dropping them");
      messages_.clear();
    }
  }
}

bool MatchmakingManager::Receive() {
  if (messages_.empty()) {
    return false;
  }
  received_ = std::move(messages_.front());
  messages_.pop_front();
  return true;
}

std::vector<MatchmakingEvent> MatchmakingManager::Poll() {
  for (MatchmakingEvent& event : client_.Poll()) {
    OnService(std::move(event));
  }
  for (PeerEvent& event : mesh_.Poll()) {
    OnPeer(std::move(event));
  }
  if (client_.is_online()) {
    Clock::time_point now = Clock::now();
    if (match_ && !match_->over && match_->repair_at &&
        now >= *match_->repair_at) {
      match_->repair_at.reset();
      if (!match_->peers_known || !MissingPeers().empty()) {
        rejoin_ = true;
        if (++match_->repairs < kMaxRepairs) {
          match_->repair_at = now + kRepairInterval;
        }
        Gather();
      }
    }
    bool settled = match_ && match_->peers_known && MissingPeers().empty();
    if (now >= next_gather_ && !settled) {
      Gather();
    }
  }
  return std::exchange(events_, {});
}

void MatchmakingManager::OnService(MatchmakingEvent event) {
  version_++;
  switch (event.type) {
    case Type::kOnline:
      OnOnline(event);
      return;
    case Type::kOffline:
      online_ = false;
      sent_.reset();
      for (const auto& [request, action] : std::exchange(waiting_, {})) {
        events_.push_back(
            {.type = Type::kRefused, .reason = "offline", .request = request});
      }
      break;
    case Type::kMatched:
      DropMatch();
      searching_ = false;
      match_ = Match{.info = *event.match, .peers_known = true};
      for (const PeerOffer& offer : event.offers) {
        match_->peers.insert(offer.peer);
      }
      ConnectPeers(event.offers);
      event.offers.clear();
      break;
    case Type::kOffers:
      if (match_ && match_->info.id == event.match_id) {
        match_->peers_known = true;
        for (const PeerOffer& offer : event.offers) {
          match_->peers.insert(offer.peer);
        }
        ConnectPeers(event.offers);
      }
      return;
    case Type::kMatchEnded:
      if (!match_ || match_->info.id != event.match_id) {
        return;  // left already
      }
      match_->over = true;
      if (event.reason == "connection_failed") {
        DropMatch();
      }
      break;
    case Type::kSearching:
      searching_ = true;
      break;
    case Type::kSearchEnded:
      searching_ = false;
      break;
    case Type::kLobby:
      lobby_ = event.lobby;
      break;
    case Type::kLobbyEnded:
      lobby_.reset();
      break;
    case Type::kRefused:
      // the game never asked for these
      if (event.request == "gathered" || event.request == "report" ||
          event.request == "rejoin" || event.request == "leave_match") {
        LOG_DEBUG("Matchmaking: {} refused, {}", event.request, event.reason);
        return;
      }
      break;
    default:
      break;
  }
  events_.push_back(std::move(event));
}

void MatchmakingManager::OnOnline(const MatchmakingEvent& event) {
  player_ = event.player;
  online_ = true;
  reflectors_ = event.reflectors;
  lobby_ = event.lobby;
  searching_ = !event.queue.empty();
  sent_.reset();
  events_.push_back(event);
  if (event.match && event.match->id == left_) {
    client_.LeaveMatch();  // it did not hear about it
  } else if (event.match && (!match_ || match_->info.id != event.match->id)) {
    DropMatch();
    match_ = Match{.info = *event.match};
    match_->repair_at = Clock::now();
    events_.push_back({.type = Type::kMatched,
                       .match_id = event.match->id,
                       .match = event.match,
                       .resumed = true});
  } else if (!event.match && match_ && !match_->over) {
    // the players are still connected and may well go on
    match_->over = true;
    events_.push_back({.type = Type::kMatchEnded,
                       .reason = "forgotten",
                       .match_id = match_->info.id});
  } else if (match_ && !MissingPeers().empty()) {
    match_->repair_at = Clock::now();
  }
  Gather();
}

void MatchmakingManager::OnPeer(PeerEvent event) {
  switch (event.type) {
    case PeerEvent::Type::kGathered:
      OnGathered(event.gathering);
      break;
    case PeerEvent::Type::kConnected:
      OnPeerConnected(event);
      break;
    case PeerEvent::Type::kFailed:
      if (match_ && !match_->over) {
        LOG_WARN("Matchmaking: no way to reach {}", event.peer);
        if (!match_->ready && match_->repairs == 0) {
          // ends the match, and everybody searches again
          client_.Report(match_->info.id, event.peer, PeerPath::kFailed);
        }
        if (!match_->repair_at && match_->repairs < kMaxRepairs) {
          match_->repair_at = Clock::now() + kRepairInterval;
        }
      }
      break;
    case PeerEvent::Type::kDisconnected:
      if (match_ && !match_->over) {
        match_->repair_at = Clock::now() + kRepairDelay;
        if (player_ > event.peer) {
          *match_->repair_at += kRepairHeadStart;
        }
      }
      events_.push_back({.type = Type::kPeerLost, .peer = event.peer});
      break;
    case PeerEvent::Type::kMessage:
      events_.push_back({.type = Type::kMessage,
                         .peer = std::move(event.peer),
                         .data = std::move(event.data)});
      break;
  }
}

void MatchmakingManager::OnPeerConnected(const PeerEvent& event) {
  events_.push_back(
      {.type = Type::kPeerConnected, .peer = event.peer, .path = event.path});
  if (!match_) {
    return;
  }
  client_.Report(match_->info.id, event.peer, event.path);
  if (match_->peers_known && MissingPeers().empty()) {
    match_->repairs = 0;
    match_->repair_at.reset();
    if (!match_->ready) {
      match_->ready = true;
      events_.push_back(
          {.type = Type::kMatchReady, .match_id = match_->info.id});
    }
  }
}

void MatchmakingManager::OnGathered(const PeerGathering& gathering) {
  gathering_ = false;
  next_gather_ = Clock::now() + kGatherInterval;
  nat_ = gathering.nat;
  if (!client_.is_online()) {
    return;
  }
  PeerGathering found = gathering;
  found.region = config_.region;
  if (config_.relay_only) {
    found.candidates.clear();
  }
  if (!sent_ || !SameGathering(*sent_, found)) {
    client_.SendGathering(found);
    sent_ = std::move(found);
  }
  if (std::exchange(rejoin_, false) && match_ && !match_->over) {
    // all of them when it is not known who there is
    client_.Rejoin(match_->info.id, match_->peers_known
                                        ? MissingPeers()
                                        : std::vector<std::string>{});
  }
  for (const auto& [request, action] : std::exchange(waiting_, {})) {
    action();
  }
}

void MatchmakingManager::Gather() {
  if (!gathering_) {
    gathering_ = true;
    mesh_.Gather(reflectors_);
  }
}

void MatchmakingManager::ConnectPeers(const std::vector<PeerOffer>& offers) {
  for (PeerOffer offer : offers) {
    bool symmetric = nat_ == PeerNat::kAddressDependent ||
                     offer.nat == PeerNat::kAddressDependent;
    if (config_.relay_only) {
      offer.candidates.clear();
    }
    mesh_.Connect(offer, symmetric);
  }
}

void MatchmakingManager::DropMatch() {
  mesh_.DisconnectAll();
  match_.reset();
  messages_.clear();
  version_++;
  rejoin_ = false;
}

std::vector<std::string> MatchmakingManager::MissingPeers() const {
  std::vector<std::string> out;
  for (const std::string& peer : match_->peers) {
    if (!mesh_.IsConnected(peer)) {
      out.push_back(peer);
    }
  }
  return out;
}

void MatchmakingManager::WhenGathered(const char* request,
                                      std::function<void()> action) {
  if (sent_ || !client_.is_online()) {
    action();  // offline, the client refuses it
  } else {
    waiting_.emplace_back(request, std::move(action));
  }
}

void MatchmakingManager::Find(const std::string& queue,
                              const MatchAttributes& attributes,
                              const std::string& data) {
  if (match_ && match_->over) {
    DropMatch();
  }
  WhenGathered("find", [=, this] { client_.Find(queue, attributes, data); });
}

void MatchmakingManager::CreateLobby(const MatchAttributes& attributes,
                                     const std::string& data, int max_players) {
  WhenGathered("create_lobby", [=, this] {
    client_.CreateLobby(attributes, data, max_players);
  });
}

void MatchmakingManager::JoinLobby(const std::string& code,
                                   const std::string& data) {
  WhenGathered("join_lobby", [=, this] { client_.JoinLobby(code, data); });
}

void MatchmakingManager::CancelSearch() {
  if (std::erase_if(waiting_,
                    [](const auto& w) { return w.first == "find"; })) {
    events_.push_back({.type = Type::kSearchEnded, .reason = "cancelled"});
    return;
  }
  client_.CancelSearch();
}

void MatchmakingManager::FinishMatch(const nlohmann::json& result) {
  if (match_ && !match_->over) {
    client_.FinishMatch(match_->info.id, result);
  }
}

void MatchmakingManager::LeaveMatch() {
  if (!match_) {
    return;
  }
  if (!match_->over) {
    left_ = match_->info.id;
    client_.LeaveMatch();
  }
  DropMatch();
}

bool MatchmakingManager::Broadcast(std::span<const uint8_t> data,
                                   NetworkSendOptions options) {
  bool sent = true;
  if (match_) {
    for (const std::string& peer : match_->peers) {
      if (mesh_.IsConnected(peer)) {
        sent = mesh_.Send(peer, data, options) && sent;
      }
    }
  }
  return sent;
}

}  // namespace wiesel
