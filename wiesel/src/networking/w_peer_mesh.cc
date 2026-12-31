//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "networking/w_peer_mesh.h"

#include <charconv>

#include "util/w_logger.h"
#include "znet/codec.h"
#include "znet/init.h"
#include "znet/p2p/agent.h"
#include "znet/packet_handler.h"
#include "znet/packet_serializer.h"
#include "znet/peer_session.h"

namespace wiesel {

namespace {

namespace p2p = znet::p2p;

constexpr znet::PacketId kPeerMessagePacket = 1;
constexpr std::chrono::milliseconds kGatherTimeout{2000};

class PeerMessagePacket : public znet::Packet {
 public:
  PeerMessagePacket() : Packet(kPeerMessagePacket) {}

  std::vector<uint8_t> data;
};

class PeerMessageSerializer : public znet::PacketSerializer<PeerMessagePacket> {
 public:
  std::shared_ptr<znet::Buffer> SerializeTyped(
      std::shared_ptr<PeerMessagePacket> packet,
      std::shared_ptr<znet::Buffer> buffer) override {
    buffer->WriteInt<uint32_t>(static_cast<uint32_t>(packet->data.size()));
    buffer->Write(packet->data.data(), packet->data.size());
    return buffer;
  }

  std::shared_ptr<PeerMessagePacket> DeserializeTyped(
      std::shared_ptr<znet::Buffer> buffer) override {
    auto packet = std::make_shared<PeerMessagePacket>();
    auto size = buffer->ReadInt<uint32_t>();
    if (size > PeerMesh::kMaxMessage || size > buffer->readable_bytes()) {
      return nullptr;
    }
    packet->data.resize(size);
    buffer->Read(packet->data.data(), size);
    return packet;
  }
};

// Always numbers, 1.2.3.4:5 or [::1]:5. A name would be looked up, and what
// other players send must not make this machine do that.
std::shared_ptr<znet::InetAddress> ParseAddress(const std::string& text) {
  size_t colon = text.rfind(':');
  if (colon == std::string::npos) {
    return nullptr;
  }
  std::string host = text.substr(0, colon);
  if (host.starts_with('[') && host.ends_with(']')) {
    host = host.substr(1, host.size() - 2);
  }
  bool is_v6 = host.find(':') != std::string::npos;
  const char* allowed = is_v6 ? "0123456789abcdefABCDEF.:" : "0123456789.";
  uint16_t port = 0;
  auto [end, error] =
      std::from_chars(text.data() + colon + 1, text.data() + text.size(), port);
  if (error != std::errc() || end != text.data() + text.size() || port == 0 ||
      host.empty() || host.find_first_not_of(allowed) != std::string::npos) {
    return nullptr;
  }
  return znet::InetAddress::from(host, port);
}

PeerNat ToPeerNat(p2p::NatType type) {
  switch (type) {
    case p2p::NatType::EndpointIndependent:
      return PeerNat::kEndpointIndependent;
    case p2p::NatType::AddressDependent:
      return PeerNat::kAddressDependent;
    case p2p::NatType::Unknown:
      break;
  }
  return PeerNat::kUnknown;
}

}  // namespace

// Something the network's thread has to say.
struct PeerMesh::Report {
  PeerEvent event;
  uint64_t attempt = 0;
  uint64_t session_id = 0;
  std::shared_ptr<znet::PeerSession> session;
};

struct PeerMesh::Inbox {
  void Push(Report report) {
    std::scoped_lock lock(mutex);
    reports.push_back(std::move(report));
  }

  // Lives as long as its session. znet lets go of it after the last message,
  // so its end is the end of the connection.
  struct Handler : znet::PacketHandlerBase {
    Handler(std::shared_ptr<Inbox> inbox, std::string peer, uint64_t session_id)
        : inbox(std::move(inbox)),
          peer(std::move(peer)),
          session_id(session_id) {}

    ~Handler() override {
      inbox->Push(
          {.event = {.type = PeerEvent::Type::kDisconnected, .peer = peer},
           .session_id = session_id});
    }

    void Handle(std::shared_ptr<znet::Packet> packet) override {
      if (packet == nullptr || packet->id() != kPeerMessagePacket) {
        return;
      }
      auto& message = static_cast<PeerMessagePacket&>(*packet);
      inbox->Push({.event = {.type = PeerEvent::Type::kMessage,
                             .peer = peer,
                             .data = std::move(message.data)},
                   .session_id = session_id});
    }

    std::shared_ptr<Inbox> inbox;
    std::string peer;
    uint64_t session_id;
  };

  std::mutex mutex;
  std::vector<Report> reports;
};

PeerMesh::PeerMesh() = default;

PeerMesh::~PeerMesh() {
  Stop();
}

bool PeerMesh::Start() {
  Stop();
  if (znet::Init() != znet::Result::Success) {
    return false;
  }
  codec_ = std::make_shared<znet::Codec>();
  codec_->Add(kPeerMessagePacket, std::make_unique<PeerMessageSerializer>());
  inbox_ = std::make_shared<Inbox>();
  agent_ = std::make_unique<p2p::Agent>(p2p::AgentConfig{});
  znet::Result result = agent_->Start();
  if (result != znet::Result::Success) {
    LOG_ERROR("Cannot open a socket for other players: {}",
              znet::GetResultString(result));
    agent_ = nullptr;
    return false;
  }
  return true;
}

void PeerMesh::Stop() {
  links_.clear();
  if (agent_ != nullptr) {
    agent_->Stop();
    agent_ = nullptr;
  }
  inbox_ = nullptr;
}

void PeerMesh::Gather(const std::vector<std::string>& reflectors) {
  if (agent_ == nullptr) {
    return;
  }
  std::vector<std::shared_ptr<znet::InetAddress>> addresses;
  for (const std::string& reflector : reflectors) {
    if (auto address = ParseAddress(reflector)) {
      addresses.push_back(std::move(address));
    }
  }
  agent_->Gather(
      std::move(addresses), kGatherTimeout,
      [inbox = inbox_](p2p::Agent::GatherResult result) {
        PeerGathering gathering{.nat = ToPeerNat(result.nat_type)};
        // the best ones come first
        for (const p2p::Candidate& candidate : result.candidates) {
          if (gathering.candidates.size() < kMaxCandidates) {
            gathering.candidates.push_back(
                {.reflexive = candidate.type == p2p::CandidateType::Reflexive,
                 .address = candidate.address->readable()});
          }
        }
        inbox->Push({.event = {.type = PeerEvent::Type::kGathered,
                               .gathering = std::move(gathering)}});
      });
}

void PeerMesh::Connect(const PeerOffer& offer, bool symmetric) {
  if (agent_ == nullptr) {
    return;
  }
  p2p::PunchOffer punch;
  punch.punch_id = offer.punch_id;
  punch.is_initiator = offer.initiator;
  if (symmetric) {
    punch.relay_delay = std::chrono::milliseconds(0);
  }
  for (const PeerCandidate& candidate : offer.candidates) {
    if (auto address = ParseAddress(candidate.address)) {
      p2p::Candidate& added = punch.candidates.emplace_back();
      added.type = candidate.reflexive ? p2p::CandidateType::Reflexive
                                       : p2p::CandidateType::Host;
      added.address = std::move(address);
    }
  }
  std::string relay;
  if (auto address = ParseAddress(offer.relay_address);
      address != nullptr && offer.relay_token.size() == p2p::kRelayTokenSize) {
    relay = address->readable();
    p2p::Candidate& added = punch.candidates.emplace_back();
    added.type = p2p::CandidateType::Relayed;
    added.address = std::move(address);
    std::ranges::copy(offer.relay_token, added.relay_token.bytes.begin());
  }

  Link& link = links_[offer.peer];
  uint64_t attempt = ++attempts_;
  if (link.first_attempt == 0) {
    link.first_attempt = attempt;
  }
  link.last_attempt = attempt;
  agent_->Punch(
      std::move(punch),
      [inbox = inbox_, codec = codec_, peer = offer.peer, attempt, relay](
          znet::Result, std::shared_ptr<znet::PeerSession> session) {
        Report report{.event = {.type = PeerEvent::Type::kFailed, .peer = peer},
                      .attempt = attempt};
        if (session != nullptr) {
          report.event.type = PeerEvent::Type::kConnected;
          report.event.path = session->remote_address()->readable() == relay
                                  ? PeerPath::kRelayed
                                  : PeerPath::kDirect;
          report.session_id = session->id();
          report.session = session;
          // a second attempt can lead to a session that is in use already
          if (session->user_pointer<Inbox>() == nullptr) {
            session->SetUserPointer(inbox);
            session->SetCodec(codec);
            session->SetHandler(
                std::make_shared<Inbox::Handler>(inbox, peer, session->id()));
          }
        }
        inbox->Push(std::move(report));
      });
}

void PeerMesh::Disconnect(const std::string& peer) {
  auto it = links_.find(peer);
  if (it == links_.end()) {
    return;
  }
  if (it->second.session != nullptr) {
    it->second.session->Close();
  }
  links_.erase(it);
}

void PeerMesh::DisconnectAll() {
  while (!links_.empty()) {
    Disconnect(std::string(links_.begin()->first));
  }
}

bool PeerMesh::IsConnected(const std::string& peer) const {
  auto it = links_.find(peer);
  return it != links_.end() && it->second.session != nullptr;
}

bool PeerMesh::Send(const std::string& peer, std::span<const uint8_t> data,
                    NetworkSendOptions options) {
  auto it = links_.find(peer);
  if (it == links_.end() || it->second.session == nullptr ||
      data.size() > kMaxMessage) {
    return false;
  }
  auto packet = std::make_shared<PeerMessagePacket>();
  packet->data.assign(data.begin(), data.end());
  return it->second.session->SendPacket(std::move(packet),
                                        znet::SendOptions()
                                            .Reliable(options.reliable)
                                            .Ordered(options.ordered)
                                            .Channel(options.channel)) ==
         znet::Result::Success;
}

void PeerMesh::OnResolved(const Report& report, std::vector<PeerEvent>& out) {
  auto it = links_.find(report.event.peer);
  bool known = it != links_.end() && report.attempt >= it->second.first_attempt;
  if (report.session == nullptr) {
    if (known && report.attempt == it->second.last_attempt &&
        it->second.session == nullptr) {
      out.push_back(report.event);
    }
    return;
  }
  if (!known) {
    report.session->Close();
    return;
  }
  std::shared_ptr<znet::PeerSession>& current = it->second.session;
  if (current == report.session) {
    return;
  }
  if (current != nullptr) {
    // the other side started over, so whatever it knew is gone
    current->Close();
    out.push_back(
        {.type = PeerEvent::Type::kDisconnected, .peer = report.event.peer});
  }
  current = report.session;
  out.push_back(report.event);
}

std::vector<PeerEvent> PeerMesh::Poll() {
  std::vector<PeerEvent> out;
  if (inbox_ == nullptr) {
    return out;
  }
  std::vector<Report> reports;
  {
    std::scoped_lock lock(inbox_->mutex);
    reports.swap(inbox_->reports);
  }
  for (Report& report : reports) {
    if (report.event.type == PeerEvent::Type::kGathered) {
      out.push_back(std::move(report.event));
      continue;
    }
    if (report.event.type == PeerEvent::Type::kConnected ||
        report.event.type == PeerEvent::Type::kFailed) {
      OnResolved(report, out);
      continue;
    }
    // of a session that was replaced or closed here
    auto it = links_.find(report.event.peer);
    if (it == links_.end() || it->second.session == nullptr ||
        it->second.session->id() != report.session_id) {
      continue;
    }
    if (report.event.type == PeerEvent::Type::kDisconnected) {
      it->second.session = nullptr;
    }
    out.push_back(std::move(report.event));
  }
  return out;
}

}  // namespace wiesel
