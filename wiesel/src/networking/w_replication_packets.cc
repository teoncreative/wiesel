
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "networking/w_replication_packets.h"

#include "networking/w_network.h"
#include "networking/w_replication_types.h"

namespace wiesel {

urkern::UUID UuidFromHalves(uint64_t hi, uint64_t lo) {
  urkern::UUID::bytes bytes;
  for (int i = 0; i < 8; i++) {
    bytes[i] = static_cast<uint8_t>((hi >> (56 - i * 8)) & 0xFF);
    bytes[8 + i] = static_cast<uint8_t>((lo >> (56 - i * 8)) & 0xFF);
  }
  return urkern::UUID(bytes);
}

static void WriteHandle(znet::Buffer& buffer, const AssetHandle& handle) {
  buffer.WriteInt<uint64_t>(handle.id.hi());
  buffer.WriteInt<uint64_t>(handle.id.lo());
}

static AssetHandle ReadHandle(znet::Buffer& buffer) {
  uint64_t hi = buffer.ReadInt<uint64_t>();
  uint64_t lo = buffer.ReadInt<uint64_t>();
  return AssetHandle(UuidFromHalves(hi, lo));
}

// EntitySpawnPacketSerializer

std::shared_ptr<znet::Buffer> EntitySpawnPacketSerializer::SerializeTyped(
    std::shared_ptr<EntitySpawnPacket> packet,
    std::shared_ptr<znet::Buffer> buffer) {
  buffer->WriteInt<uint32_t>(packet->net_id);
  buffer->WriteInt<uint32_t>(packet->parent_net_id);
  buffer->WriteInt<uint64_t>(packet->uuid_hi);
  buffer->WriteInt<uint64_t>(packet->uuid_lo);
  buffer->WriteString(packet->entity_name);
  buffer->WriteInt<uint16_t>(static_cast<uint16_t>(packet->tags.size()));
  for (const std::string& tag : packet->tags) {
    buffer->WriteString(tag);
  }
  buffer->WriteInt<uint8_t>(packet->authority);
  buffer->WriteInt<uint64_t>(packet->owner_session_id);
  WriteHandle(*buffer, packet->scene);

  if (packet->component_data && packet->component_data->size() > 0) {
    uint16_t data_size =
        static_cast<uint16_t>(packet->component_data->size());
    buffer->WriteInt<uint16_t>(data_size);
    buffer->Write(packet->component_data->data(),
                  packet->component_data->size());
  } else {
    buffer->WriteInt<uint16_t>(0);
  }

  return buffer;
}

std::shared_ptr<EntitySpawnPacket>
EntitySpawnPacketSerializer::DeserializeTyped(
    std::shared_ptr<znet::Buffer> buffer) {
  auto packet = std::make_shared<EntitySpawnPacket>();
  packet->net_id = buffer->ReadInt<uint32_t>();
  packet->parent_net_id = buffer->ReadInt<uint32_t>();
  packet->uuid_hi = buffer->ReadInt<uint64_t>();
  packet->uuid_lo = buffer->ReadInt<uint64_t>();
  packet->entity_name = buffer->ReadString();
  uint16_t tag_count = buffer->ReadInt<uint16_t>();
  packet->tags.reserve(tag_count);
  for (uint16_t i = 0; i < tag_count; i++) {
    packet->tags.push_back(buffer->ReadString());
  }
  packet->authority = buffer->ReadInt<uint8_t>();
  packet->owner_session_id = buffer->ReadInt<uint64_t>();
  packet->scene = ReadHandle(*buffer);

  uint16_t data_size = buffer->ReadInt<uint16_t>();
  if (data_size > 0) {
    packet->component_data = std::make_shared<znet::Buffer>(
        buffer->read_cursor_data(), data_size);
    buffer->SkipRead(data_size);
  }

  return packet;
}

// EntityDestroyPacketSerializer

std::shared_ptr<znet::Buffer> EntityDestroyPacketSerializer::SerializeTyped(
    std::shared_ptr<EntityDestroyPacket> packet,
    std::shared_ptr<znet::Buffer> buffer) {
  buffer->WriteInt<uint32_t>(packet->net_id);
  return buffer;
}

std::shared_ptr<EntityDestroyPacket>
EntityDestroyPacketSerializer::DeserializeTyped(
    std::shared_ptr<znet::Buffer> buffer) {
  auto packet = std::make_shared<EntityDestroyPacket>();
  packet->net_id = buffer->ReadInt<uint32_t>();
  return packet;
}

// EntityStatePacketSerializer

std::shared_ptr<znet::Buffer> EntityStatePacketSerializer::SerializeTyped(
    std::shared_ptr<EntityStatePacket> packet,
    std::shared_ptr<znet::Buffer> buffer) {
  uint16_t count = static_cast<uint16_t>(packet->updates.size());
  buffer->WriteInt<uint16_t>(count);

  for (const auto& update : packet->updates) {
    buffer->WriteInt<uint32_t>(update.net_id);

    if (update.component_data && update.component_data->size() > 0) {
      uint16_t data_size =
          static_cast<uint16_t>(update.component_data->size());
      buffer->WriteInt<uint16_t>(data_size);
      buffer->Write(update.component_data->data(),
                    update.component_data->size());
    } else {
      buffer->WriteInt<uint16_t>(0);
    }
  }

  return buffer;
}

std::shared_ptr<EntityStatePacket>
EntityStatePacketSerializer::DeserializeTyped(
    std::shared_ptr<znet::Buffer> buffer) {
  auto packet = std::make_shared<EntityStatePacket>();
  uint16_t count = buffer->ReadInt<uint16_t>();

  packet->updates.reserve(count);
  for (uint16_t i = 0; i < count; i++) {
    EntityStatePacket::EntityUpdate update;
    update.net_id = buffer->ReadInt<uint32_t>();

    uint16_t data_size = buffer->ReadInt<uint16_t>();
    if (data_size > 0) {
      update.component_data = std::make_shared<znet::Buffer>(
          buffer->read_cursor_data(), data_size);
      buffer->SkipRead(data_size);
    }

    packet->updates.push_back(std::move(update));
  }

  return packet;
}

// EntityOwnershipPacketSerializer

std::shared_ptr<znet::Buffer> EntityOwnershipPacketSerializer::SerializeTyped(
    std::shared_ptr<EntityOwnershipPacket> packet,
    std::shared_ptr<znet::Buffer> buffer) {
  buffer->WriteInt<uint32_t>(packet->net_id);
  buffer->WriteInt<uint8_t>(packet->authority);
  buffer->WriteInt<uint64_t>(packet->owner_session_id);
  return buffer;
}

std::shared_ptr<EntityOwnershipPacket>
EntityOwnershipPacketSerializer::DeserializeTyped(
    std::shared_ptr<znet::Buffer> buffer) {
  auto packet = std::make_shared<EntityOwnershipPacket>();
  packet->net_id = buffer->ReadInt<uint32_t>();
  packet->authority = buffer->ReadInt<uint8_t>();
  packet->owner_session_id = buffer->ReadInt<uint64_t>();
  return packet;
}

// RpcPacketSerializer

std::shared_ptr<znet::Buffer> RpcPacketSerializer::SerializeTyped(
    std::shared_ptr<RpcPacket> packet,
    std::shared_ptr<znet::Buffer> buffer) {
  buffer->WriteInt<uint32_t>(packet->net_id);
  buffer->WriteInt<uint8_t>(static_cast<uint8_t>(packet->direction));
  buffer->WriteString(packet->rpc_name);

  if (packet->args_data && packet->args_data->size() > 0) {
    uint16_t args_size = static_cast<uint16_t>(packet->args_data->size());
    buffer->WriteInt<uint16_t>(args_size);
    buffer->Write(packet->args_data->data(), packet->args_data->size());
  } else {
    buffer->WriteInt<uint16_t>(0);
  }
  return buffer;
}

std::shared_ptr<RpcPacket> RpcPacketSerializer::DeserializeTyped(
    std::shared_ptr<znet::Buffer> buffer) {
  auto packet = std::make_shared<RpcPacket>();
  packet->net_id = buffer->ReadInt<uint32_t>();
  packet->direction = static_cast<RpcDirection>(buffer->ReadInt<uint8_t>());
  packet->rpc_name = buffer->ReadString();

  uint16_t args_size = buffer->ReadInt<uint16_t>();
  if (args_size > 0) {
    packet->args_data = std::make_shared<znet::Buffer>(
        buffer->read_cursor_data(), args_size);
    buffer->SkipRead(args_size);
  }
  return packet;
}

// SyncVarUpdatePacketSerializer

std::shared_ptr<znet::Buffer> SyncVarUpdatePacketSerializer::SerializeTyped(
    std::shared_ptr<SyncVarUpdatePacket> packet,
    std::shared_ptr<znet::Buffer> buffer) {
  buffer->WriteInt<uint32_t>(packet->net_id);
  uint16_t count = static_cast<uint16_t>(packet->vars.size());
  buffer->WriteInt<uint16_t>(count);
  for (const auto& var : packet->vars) {
    buffer->WriteString(var.name);
    buffer->WriteString(var.json_value);
  }
  return buffer;
}

std::shared_ptr<SyncVarUpdatePacket>
SyncVarUpdatePacketSerializer::DeserializeTyped(
    std::shared_ptr<znet::Buffer> buffer) {
  auto packet = std::make_shared<SyncVarUpdatePacket>();
  packet->net_id = buffer->ReadInt<uint32_t>();
  uint16_t count = buffer->ReadInt<uint16_t>();
  packet->vars.reserve(count);
  for (uint16_t i = 0; i < count; i++) {
    SyncVarUpdatePacket::VarEntry entry;
    entry.name = buffer->ReadString();
    entry.json_value = buffer->ReadString();
    packet->vars.push_back(std::move(entry));
  }
  return packet;
}

// SceneLoadPacketSerializer

std::shared_ptr<znet::Buffer> SceneLoadPacketSerializer::SerializeTyped(
    std::shared_ptr<SceneLoadPacket> packet,
    std::shared_ptr<znet::Buffer> buffer) {
  WriteHandle(*buffer, packet->scene);
  WriteHandle(*buffer, packet->loading_scene);
  buffer->WriteInt<uint8_t>(packet->load_mode);
  return buffer;
}

std::shared_ptr<SceneLoadPacket> SceneLoadPacketSerializer::DeserializeTyped(
    std::shared_ptr<znet::Buffer> buffer) {
  auto packet = std::make_shared<SceneLoadPacket>();
  packet->scene = ReadHandle(*buffer);
  packet->loading_scene = ReadHandle(*buffer);
  packet->load_mode = buffer->ReadInt<uint8_t>();
  return packet;
}

// GameRulesPacketSerializer

std::shared_ptr<znet::Buffer> GameRulesPacketSerializer::SerializeTyped(
    std::shared_ptr<GameRulesPacket> packet,
    std::shared_ptr<znet::Buffer> buffer) {
  buffer->WriteFloat(packet->rules.time_scale);
  buffer->WriteInt<uint8_t>(packet->rules.cheats ? 1 : 0);
  buffer->WriteString(packet->rules.compatibility);
  return buffer;
}

std::shared_ptr<GameRulesPacket> GameRulesPacketSerializer::DeserializeTyped(
    std::shared_ptr<znet::Buffer> buffer) {
  GameRules rules;
  rules.time_scale = std::max(buffer->ReadFloat(), 0.0f);
  rules.cheats = buffer->ReadInt<uint8_t>() != 0;
  rules.compatibility = buffer->ReadString();
  return std::make_shared<GameRulesPacket>(rules);
}

// Registration

void RegisterReplicationPackets(NetworkManager& network) {
  network.RegisterPacket(kEntitySpawnPacket,
                         std::make_unique<EntitySpawnPacketSerializer>());
  network.RegisterPacket(kEntityDestroyPacket,
                         std::make_unique<EntityDestroyPacketSerializer>());
  network.RegisterPacket(kEntityStatePacket,
                         std::make_unique<EntityStatePacketSerializer>());
  network.RegisterPacket(kEntityOwnershipPacket,
                         std::make_unique<EntityOwnershipPacketSerializer>());
  network.RegisterPacket(kRpcPacket,
                         std::make_unique<RpcPacketSerializer>());
  network.RegisterPacket(kSyncVarUpdatePacket,
                         std::make_unique<SyncVarUpdatePacketSerializer>());
  network.RegisterPacket(kSceneLoadPacket,
                         std::make_unique<SceneLoadPacketSerializer>());
  network.RegisterPacket(kGameRulesPacket,
                         std::make_unique<GameRulesPacketSerializer>());
}

}  // namespace wiesel
