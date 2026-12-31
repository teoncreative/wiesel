
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "networking/w_replication_manager.h"

#include "behavior/w_behavior.h"
#include "game/w_game_info.h"
#include "networking/w_network.h"
#include "networking/w_network_component_serializer.h"
#include "networking/w_network_scene_manager.h"
#include "scene/w_scene.h"
#include "scene/w_scene_manager.h"
#include "util/w_command.h"
#include "util/w_logger.h"
#include "w_engine.h"
#include "znet/buffer.h"
#include "znet/packet_handler.h"
#include "znet/peer_session.h"
#include "math/w_math.h"

namespace wiesel {

void ReplicationManager::Update(float delta_time) {
  auto& network = Engine::network();
  if (has_server_rules_ && network.role() != NetworkRole::kClient) {
    has_server_rules_ = false;
    Engine::app().SetTimeScale(1.0f);
    DeveloperConsole::Get().ResetCheats();
  }
  if (network.role() == NetworkRole::kNone) {
    return;
  }

  if (!handlers_registered_) {
    RegisterPacketHandlers();
    handlers_registered_ = true;
  }

  ProcessIncomingCommands();

  if (network.is_server()) {
    ShareGameRules();
    ServerHandleSpawnsAndDestroys();
  }

  SendOwnedEntityState(delta_time);
  InterpolateRemoteEntities(delta_time);
  ApplyPredictionCorrections(delta_time);
}

// Of this machine, as they are now.
static GameRules CurrentRules() {
  return {.time_scale = Engine::app().GetTimeScale(),
          .cheats = DeveloperConsole::Get().cheats(),
          .compatibility = Engine::game_source().compatibility};
}

void ReplicationManager::ShareGameRules() {
  const GameRules rules = CurrentRules();
  if (rules != shared_rules_) {
    shared_rules_ = rules;
    Engine::network().Broadcast(std::make_shared<GameRulesPacket>(rules),
                                kNetworkSendControl);
  }
}

void ReplicationManager::ProcessIncomingCommands() {
  std::vector<ReplicationCommand> commands;
  {
    std::scoped_lock lock(command_mutex_);
    commands.swap(pending_commands_);
  }

  // Process deferred spawns for scenes that finished loading
  {
    std::vector<AssetHandle> loaded;
    for (const AssetHandle& scene : loading_scenes_) {
      if (Engine::scene_manager().FindScene(scene)) {
        loaded.push_back(scene);
      }
    }
    for (const AssetHandle& scene : loaded) {
      loading_scenes_.erase(scene);
      auto it = deferred_spawns_.find(scene);
      if (it != deferred_spawns_.end()) {
        LOG_INFO("Processing {} deferred spawns for scene '{}'",
                 it->second.size(), scene.ToString());
        for (auto& deferred_cmd : it->second) {
          commands.push_back(std::move(deferred_cmd));
        }
        deferred_spawns_.erase(it);
      }
    }
  }

  for (ReplicationCommand& cmd : commands) {
    switch (cmd.type) {
      case ReplicationCommand::kSceneLoad: {
        auto packet = std::static_pointer_cast<SceneLoadPacket>(cmd.packet);
        LOG_INFO("Server requested scene load: '{}' (mode {})",
                 packet->scene.ToString(),
                 static_cast<int>(packet->load_mode));

        loading_scenes_.insert(packet->scene);

        if (packet->loading_scene.IsValid()) {
          Engine::scene_manager().LoadSceneWithLoading(packet->scene,
                                                       packet->loading_scene);
        } else {
          LoadSceneMode mode = (packet->load_mode == 1)
                                   ? LoadSceneMode::Additive
                                   : LoadSceneMode::Single;
          Engine::scene_manager().LoadSceneAsync(packet->scene, mode);
        }
        break;
      }

      case ReplicationCommand::kGameRules: {
        // A server does not take it from a client.
        if (Engine::network().role() == NetworkRole::kClient) {
          const GameRules& rules =
              std::static_pointer_cast<GameRulesPacket>(cmd.packet)->rules;
          const std::string& own = Engine::game_source().compatibility;
          if (rules.compatibility != own) {
            DCON_LOG_ERROR(
                "Disconnected, the server has another version of the game: "
                "'{}', and this is '{}'",
                rules.compatibility, own);
            Engine::app().SubmitToMainThread(
                []() { Engine::network().Disconnect(); });
            break;
          }
          has_server_rules_ = true;
          Engine::app().SetTimeScale(rules.time_scale);
          DeveloperConsole::Get().SetCheats(rules.cheats);
        }
        break;
      }

      case ReplicationCommand::kSpawn: {
        auto packet =
            std::static_pointer_cast<EntitySpawnPacket>(cmd.packet);

        if (packet->scene.IsValid() &&
            !Engine::scene_manager().FindScene(packet->scene)) {
          deferred_spawns_[packet->scene].push_back(cmd);
          LOG_DEBUG("Deferred entity spawn net_id={} for scene '{}'",
                    packet->net_id, packet->scene.ToString());
          break;
        }

        SpawnEntityFromPacket(packet);
        break;
      }

      case ReplicationCommand::kDestroy: {
        auto packet =
            std::static_pointer_cast<EntityDestroyPacket>(cmd.packet);

        auto it = net_id_to_entity_.find(packet->net_id);
        if (it != net_id_to_entity_.end()) {
          EntityRef ref = it->second;
          Entity entity = ref.Resolve();
          if (entity) {
            entity.RemoveFromScene();
          }
          net_id_to_entity_.erase(it);
          LOG_DEBUG("Replicated entity destroy: net_id={}", packet->net_id);
        }
        break;
      }

      case ReplicationCommand::kState: {
        auto packet =
            std::static_pointer_cast<EntityStatePacket>(cmd.packet);

        for (auto& update : packet->updates) {
          auto it = net_id_to_entity_.find(update.net_id);
          if (it == net_id_to_entity_.end()) {
            continue;
          }

          Entity entity = it->second.Resolve();
          if (!entity) {
            continue;
          }
          if (!update.component_data || update.component_data->size() == 0) {
            continue;
          }

          auto& net_id = entity.GetComponent<NetworkIdentityComponent>();

          // An entity this machine simulates but does not own the truth of is
          // a prediction: the owning client's own character while the host is
          // authoritative. Its state arrives as a correction to blend toward
          // rather than a snapshot to interpolate between, because the local
          // simulation is still running and must not be overwritten outright.
          if (!net_id.is_remote) {
            if (!IsLocallyAuthoritative(net_id) &&
                entity.HasComponent<TransformComponent>()) {
              auto& tc = entity.GetComponent<TransformComponent>();
              glm::vec3 predicted_position = tc.GetPosition();
              glm::vec3 predicted_rotation = tc.GetRotation();

              NetworkComponentSerializerRegistry::DeserializeAll(
                  entity, *update.component_data);

              net_id.correction_position = tc.GetPosition();
              net_id.correction_rotation = tc.GetRotation();
              net_id.has_correction = true;

              // Put the prediction back; the blend in ApplyPredictionCorrections
              // walks it toward the authoritative pose.
              tc.SetPosition(predicted_position);
              tc.SetRotation(predicted_rotation);
            }
            continue;
          }

          // Capture pre-snapshot for interpolation
          TransformSnapshot pre_snapshot;
          bool has_transform = entity.HasComponent<TransformComponent>();
          if (has_transform) {
            auto& tc = entity.GetComponent<TransformComponent>();
            pre_snapshot.position = tc.GetPosition();
            pre_snapshot.rotation = tc.GetRotation();
            pre_snapshot.scale = tc.GetScale();
          }

          NetworkComponentSerializerRegistry::DeserializeAll(
              entity, *update.component_data);

          // Set up interpolation
          if (has_transform) {
            auto& tc = entity.GetComponent<TransformComponent>();
            net_id.from_snapshot = pre_snapshot;
            net_id.to_snapshot.position = tc.GetPosition();
            net_id.to_snapshot.rotation = tc.GetRotation();
            net_id.to_snapshot.scale = tc.GetScale();
            net_id.interp_elapsed = 0.0f;
            net_id.has_snapshots = true;

            tc.SetPosition(pre_snapshot.position);
            tc.SetRotation(pre_snapshot.rotation);
            tc.SetScale(pre_snapshot.scale);
          }

          // On the server, mark dirty so we rebroadcast to other clients
          if (Engine::network().is_server()) {
            net_id.dirty_components.set();
          }
        }
        break;
      }

      case ReplicationCommand::kOwnership: {
        auto packet =
            std::static_pointer_cast<EntityOwnershipPacket>(cmd.packet);

        auto it = net_id_to_entity_.find(packet->net_id);
        if (it != net_id_to_entity_.end()) {
          Entity entity = it->second.Resolve();
          if (!entity) {
            break;
          }
          auto& net_id = entity.GetComponent<NetworkIdentityComponent>();
          net_id.authority =
              static_cast<NetworkAuthority>(packet->authority);
          net_id.owner_session_id = packet->owner_session_id;
        }
        break;
      }

      case ReplicationCommand::kRpc: {
        auto packet = std::static_pointer_cast<RpcPacket>(cmd.packet);

        auto it = net_id_to_entity_.find(packet->net_id);
        if (it == net_id_to_entity_.end()) {
          break;
        }

        Entity entity = it->second.Resolve();
        if (!entity) {
          break;
        }
        Scene* scene = entity.GetScene();
        if (!scene->HasComponent<BehaviorsComponent>(entity.handle())) {
          break;
        }

        std::string args_json;
        if (packet->args_data && packet->args_data->size() > 0) {
          packet->args_data->set_read_cursor(0);
          args_json = packet->args_data->ReadString();
        }

        auto& behaviors =
            scene->GetComponent<BehaviorsComponent>(entity.handle());
        for (auto& [name, behavior] : behaviors.behaviors_) {
          if (behavior && behavior->IsEnabled()) {
            if (packet->direction == RpcDirection::kToServer) {
              behavior->OnServerRpc(packet->rpc_name, args_json);
            } else {
              behavior->OnClientRpc(packet->rpc_name, args_json);
            }
          }
        }
        break;
      }

      case ReplicationCommand::kSyncVar: {
        auto packet =
            std::static_pointer_cast<SyncVarUpdatePacket>(cmd.packet);

        auto it = net_id_to_entity_.find(packet->net_id);
        if (it == net_id_to_entity_.end()) {
          break;
        }

        Entity entity = it->second.Resolve();
        if (!entity) {
          break;
        }
        auto& net_id = entity.GetComponent<NetworkIdentityComponent>();

        for (auto& var : packet->vars) {
          auto parsed = nlohmann::json::parse(var.json_value, nullptr, false);
          net_id.sync_vars[var.name] = parsed;

          // Mark as sent so we don't echo it back to the sender
          net_id.sync_vars_last_sent[var.name] = parsed;

          Scene* scene = entity.GetScene();
          if (scene->HasComponent<BehaviorsComponent>(entity.handle())) {
            auto& behaviors =
                scene->GetComponent<BehaviorsComponent>(entity.handle());
            for (auto& [bname, behavior] : behaviors.behaviors_) {
              if (behavior && behavior->IsEnabled()) {
                behavior->OnSyncVarChanged(var.name);
              }
            }
          }
        }

        // Server: rebroadcast to other clients
        if (Engine::network().is_server()) {
          Engine::network().Broadcast(packet, kNetworkSendSyncVar);
        }
        break;
      }
    }
  }
}

void ReplicationManager::ServerHandleSpawnsAndDestroys() {
  auto& network = Engine::network();

  // Late joiner full state syncs
  {
    std::vector<uint64_t> sessions_to_sync;
    {
      std::scoped_lock lock(sync_mutex_);
      sessions_to_sync.swap(pending_full_sync_);
    }
    for (uint64_t session_id : sessions_to_sync) {
      SendFullStateToSession(session_id);
    }
  }

  // Pending entity destroys
  {
    std::vector<uint32_t> destroys;
    {
      std::scoped_lock lock(destroy_mutex_);
      destroys.swap(pending_destroys_);
    }
    for (uint32_t net_id : destroys) {
      auto packet = std::make_shared<EntityDestroyPacket>();
      packet->net_id = net_id;
      network.Broadcast(packet, kNetworkSendControl);
      net_id_to_entity_.erase(net_id);
    }
  }

  // Pending entity spawns - two passes so parents have net_ids before children
  // build their packets (BuildSpawnPacket reads the parent's net_id).
  for (auto& scene_ptr : Engine::scene_manager().GetLoadedScenes()) {
    auto& registry = scene_ptr->GetRegistry();
    auto spawn_view = registry.view<NetworkIdentityComponent>();

    // Pass 1: assign net_ids
    for (entt::entity ent : spawn_view) {
      auto& net_id = spawn_view.get<NetworkIdentityComponent>(ent);
      if (!net_id.pending_spawn || net_id.net_id != 0) {
        continue;
      }
      net_id.net_id = AllocateNetId();
      net_id_to_entity_.emplace(net_id.net_id,
                                EntityRef(ent, scene_ptr->GetHandle()));
      if (net_id.authority == NetworkAuthority::kClient) {
        net_id.is_remote = true;
      }
    }

    // Pass 2: build and broadcast spawn packets
    for (entt::entity ent : spawn_view) {
      auto& net_id = spawn_view.get<NetworkIdentityComponent>(ent);
      if (!net_id.pending_spawn) {
        continue;
      }
      Entity entity(ent, scene_ptr.get());
      auto packet = BuildSpawnPacket(entity, net_id);
      network.Broadcast(packet, kNetworkSendControl);
      net_id.pending_spawn = false;
      LOG_DEBUG("Replicated entity spawn: net_id={} name={} entity={}",
                net_id.net_id, packet->entity_name, entity);
    }
  }
}

void ReplicationManager::SendOwnedEntityState(float delta_time) {
  auto& network = Engine::network();
  float tick_interval = network.tick_interval();

  send_accumulator_ += delta_time;
  if (send_accumulator_ < tick_interval) {
    return;
  }
  send_accumulator_ -= tick_interval;

  auto state_packet = std::make_shared<EntityStatePacket>();

  for (auto& scene_ptr : Engine::scene_manager().GetLoadedScenes()) {
    auto& registry = scene_ptr->GetRegistry();
    auto view = registry.view<NetworkIdentityComponent>();

    for (auto ent : view) {
      auto& net_id = registry.get<NetworkIdentityComponent>(ent);

      if (net_id.pending_spawn || net_id.net_id == 0) {
        continue;
      }

      if (net_id.dirty_components.none()) {
        continue;
      }

      Entity entity{ent, scene_ptr.get()};
      auto buf = std::make_shared<znet::Buffer>();
      NetworkComponentSerializerRegistry::SerializeDirty(entity, net_id, *buf);

      if (buf->size() > 0) {
        EntityStatePacket::EntityUpdate update;
        update.net_id = net_id.net_id;
        update.component_data = buf;
        state_packet->updates.push_back(std::move(update));
      }

      net_id.dirty_components.reset();
    }

    // Send dirty sync vars
    for (auto ent : view) {
      auto& net_id = registry.get<NetworkIdentityComponent>(ent);
      if (net_id.pending_spawn || net_id.net_id == 0) {
        continue;
      }

      auto sync_var_packet = std::make_shared<SyncVarUpdatePacket>();
      sync_var_packet->net_id = net_id.net_id;

      for (auto& [name, value] : net_id.sync_vars) {
        auto last_it = net_id.sync_vars_last_sent.find(name);
        if (last_it != net_id.sync_vars_last_sent.end() &&
            last_it->second == value) {
          continue;
        }

        SyncVarUpdatePacket::VarEntry entry;
        entry.name = name;
        entry.json_value = value.dump();
        sync_var_packet->vars.push_back(std::move(entry));
        net_id.sync_vars_last_sent[name] = value;
      }

      // Sync vars are deltas: only changed entries are sent, and the sender
      // records them as sent. A dropped update is never resent, so this has to
      // be reliable.
      if (!sync_var_packet->vars.empty()) {
        if (network.is_server()) {
          network.Broadcast(sync_var_packet, kNetworkSendSyncVar);
        } else {
          network.SendToServer(sync_var_packet, kNetworkSendSyncVar);
        }
      }
    }
  }

  // Snapshots go out unreliable-sequenced: a dropped one is not worth
  // retransmitting because the next tick carries a newer value, and one that
  // arrives late is worth dropping for the same reason.
  //
  // This holds only for components that are re-dirtied continuously, because
  // SerializeDirty above sends changed components and then clears the dirty
  // bits, so a dropped snapshot loses that delta until something dirties the
  // component again. A transform on a moving entity re-dirties every tick and
  // heals itself. A value that changes once and then sits still does not, and
  // belongs in a sync var instead, which is reliable and tracks last-sent
  // state per entry.
  if (!state_packet->updates.empty()) {
    if (network.is_server()) {
      network.Broadcast(state_packet, kNetworkSendState);
    } else {
      network.SendToServer(state_packet, kNetworkSendState);
    }
  }
}

bool ReplicationManager::IsLocallyAuthoritative(
    const NetworkIdentityComponent& net_id) {
  auto& network = Engine::network();
  if (network.role() == NetworkRole::kNone) {
    return true;
  }
  if (net_id.authority == NetworkAuthority::kServer) {
    return network.is_server();
  }
  // Client authority: the owning session decides, and on a listen server that
  // is session zero.
  if (network.is_server() && !network.is_client()) {
    return net_id.owner_session_id == 0;
  }
  return net_id.owner_session_id == network.local_session_id();
}

void ReplicationManager::ApplyPredictionCorrections(float delta_time) {
  float blend = Engine::network().prediction_blend();
  float snap_distance = Engine::network().prediction_snap_distance();

  for (auto& scene_ptr : Engine::scene_manager().GetLoadedScenes()) {
    auto& registry = scene_ptr->GetRegistry();
    auto view = registry.view<NetworkIdentityComponent, TransformComponent>();

    for (entt::entity ent : view) {
      auto& net_id = view.get<NetworkIdentityComponent>(ent);
      if (!net_id.has_correction) {
        continue;
      }

      auto& tc = view.get<TransformComponent>(ent);
      glm::vec3 error = net_id.correction_position - tc.GetPosition();

      // A large error is a divergence the blend would take too long to close,
      // so it snaps. Small ones are the ordinary pull of a load the host is
      // simulating and this machine is not, and those get walked in.
      if (glm::length(error) > snap_distance) {
        tc.SetPosition(net_id.correction_position);
        tc.SetRotation(net_id.correction_rotation);
        net_id.has_correction = false;
        continue;
      }

      float t = std::min(blend * delta_time, 1.0f);
      tc.SetPosition(tc.GetPosition() + error * t);

      if (glm::length(error) < 0.001f) {
        net_id.has_correction = false;
      }
    }
  }
}

void ReplicationManager::InterpolateRemoteEntities(float delta_time) {
  float tick_interval = Engine::network().tick_interval();

  for (auto& scene_ptr : Engine::scene_manager().GetLoadedScenes()) {
    auto& registry = scene_ptr->GetRegistry();

    auto view =
        registry.view<NetworkIdentityComponent, TransformComponent>();
    for (entt::entity ent : view) {
      auto& net_id = view.get<NetworkIdentityComponent>(ent);

      if (!net_id.has_snapshots) {
        continue;
      }

      net_id.interp_elapsed += delta_time;
      float t = (tick_interval > 0.0f)
                    ? std::min(net_id.interp_elapsed / tick_interval, 1.0f)
                    : 1.0f;

      auto& tc = view.get<TransformComponent>(ent);
      tc.SetPosition(glm::mix(net_id.from_snapshot.position,
                              net_id.to_snapshot.position, t));
      // Rotation is slerped as a quaternion rather than mixed as euler
      // angles. Mixing euler takes the long way round the 180 degree wrap, so
      // an object turning past it spins backwards through a whole revolution
      // on every machine except the one simulating it.
      glm::quat from_rotation = math::EulerToQuat(net_id.from_snapshot.rotation);
      glm::quat to_rotation = math::EulerToQuat(net_id.to_snapshot.rotation);
      tc.SetRotation(
          math::QuatToEuler(glm::slerp(from_rotation, to_rotation, t)));
      tc.SetScale(glm::mix(net_id.from_snapshot.scale,
                           net_id.to_snapshot.scale, t));

      if (t >= 1.0f) {
        net_id.has_snapshots = false;
      }
    }
  }
}

void ReplicationManager::SendFullStateToSession(uint64_t session_id) {
  auto& network = Engine::network();

  for (auto& scene_ptr : Engine::scene_manager().GetLoadedScenes()) {
    auto& registry = scene_ptr->GetRegistry();

    auto view =
        registry.view<NetworkIdentityComponent, IdComponent, TagComponent>();
    for (entt::entity ent : view) {
      auto& net_id = view.get<NetworkIdentityComponent>(ent);

      if (net_id.pending_spawn || net_id.net_id == 0) {
        continue;
      }

      Entity entity{ent, scene_ptr.get()};
      auto packet = BuildSpawnPacket(entity, net_id);
      network.SendTo(session_id, packet, kNetworkSendControl);
    }
  }

  LOG_INFO("Sent full state sync to session {}", session_id);
}

std::shared_ptr<EntitySpawnPacket> ReplicationManager::BuildSpawnPacket(
    Entity& entity, const NetworkIdentityComponent& net_id) {
  auto& id_comp = entity.GetComponent<IdComponent>();
  auto& tag_comp = entity.GetComponent<TagComponent>();

  auto component_buffer = std::make_shared<znet::Buffer>();
  NetworkComponentSerializerRegistry::SerializeAll(entity, *component_buffer);

  auto packet = std::make_shared<EntitySpawnPacket>();
  packet->net_id = net_id.net_id;
  packet->uuid_hi = id_comp.Id.hi();
  packet->uuid_lo = id_comp.Id.lo();
  packet->entity_name = tag_comp.name;
  packet->tags = tag_comp.tags;
  packet->authority = static_cast<uint8_t>(net_id.authority);
  packet->owner_session_id = net_id.owner_session_id;
  packet->scene = entity.GetScene()->GetAssetHandle();
  packet->component_data = component_buffer;

  // Include parent's net_id if parent has a NetworkIdentityComponent
  auto& registry = entity.GetScene()->GetRegistry();
  if (registry.any_of<TreeComponent>(entity.handle())) {
    auto& tree = registry.get<TreeComponent>(entity.handle());
    if (tree.parent != entt::null &&
        registry.any_of<NetworkIdentityComponent>(tree.parent)) {
      packet->parent_net_id =
          registry.get<NetworkIdentityComponent>(tree.parent).net_id;
    }
  }
  return packet;
}

void ReplicationManager::SpawnEntityFromPacket(
    std::shared_ptr<EntitySpawnPacket> packet) {
  if (net_id_to_entity_.contains(packet->net_id)) {
    return;
  }

  Scene* target_scene = Engine::scene_manager().FindScene(packet->scene);
  if (!target_scene) {
    target_scene = Engine::scene_manager().GetActiveScene();
  }

  if (!target_scene) {
    if (packet->scene.IsValid()) {
      deferred_spawns_[packet->scene].push_back(
          {ReplicationCommand::kSpawn, packet});
    }
    return;
  }

  urkern::UUID uuid = UuidFromHalves(packet->uuid_hi, packet->uuid_lo);

  // An entity placed in the scene file exists on every machine that loads the
  // scene, with the same UUID, so the spawn packet for it has to adopt the
  // copy that is already here. Creating a second one leaves the client with
  // two crates: the one it loaded and the one the host sent, one of them
  // simulated locally and drifting.
  entt::entity existing = target_scene->FindEntityByUUID(uuid);
  Entity entity = existing != entt::null
                      ? Entity(existing, target_scene)
                      : target_scene->CreateEntityWithUUID(
                            uuid, packet->entity_name);
  entity.GetComponent<TagComponent>().tags = packet->tags;

  auto& net_id = entity.HasComponent<NetworkIdentityComponent>()
                     ? entity.GetComponent<NetworkIdentityComponent>()
                     : entity.AddComponent<NetworkIdentityComponent>();
  net_id.net_id = packet->net_id;
  net_id.authority = static_cast<NetworkAuthority>(packet->authority);
  net_id.owner_session_id = packet->owner_session_id;
  net_id.pending_spawn = false;

  // Determine ownership: we own it if our session matches, otherwise remote
  auto& network = Engine::network();
  if (network.is_client() && !network.is_server()) {
    net_id.is_remote =
        (net_id.owner_session_id != network.local_session_id());
  }

  if (packet->component_data && packet->component_data->size() > 0) {
    NetworkComponentSerializerRegistry::DeserializeAll(entity,
                                                       *packet->component_data);
  }

  // Initialize interpolation snapshots
  if (entity.HasComponent<TransformComponent>()) {
    auto& tc = entity.GetComponent<TransformComponent>();
    net_id.from_snapshot.position = tc.GetPosition();
    net_id.from_snapshot.rotation = tc.GetRotation();
    net_id.from_snapshot.scale = tc.GetScale();
    net_id.to_snapshot = net_id.from_snapshot;
  }

  net_id_to_entity_.emplace(packet->net_id, entity.ToRef());

  // Link to parent if specified
  if (packet->parent_net_id != 0) {
    auto parent_it = net_id_to_entity_.find(packet->parent_net_id);
    if (parent_it != net_id_to_entity_.end()) {
      Entity parent = parent_it->second.Resolve();
      if (parent && parent.GetScene() == target_scene) {
        target_scene->LinkEntities(parent.handle(), entity.handle(), false);
      }
    } else {
      LOG_WARN("Parent net_id {} not found for entity net_id {}",
               packet->parent_net_id, packet->net_id);
    }
  }

  LOG_DEBUG("Replicated entity spawn: net_id={} name={} entity={} parent={}",
            packet->net_id, packet->entity_name, entity, packet->parent_net_id);
}

void ReplicationManager::PushCommand(ReplicationCommand command) {
  std::scoped_lock lock(command_mutex_);
  pending_commands_.push_back(std::move(command));
}

void ReplicationManager::QueueFullSyncForSession(uint64_t session_id) {
  std::scoped_lock lock(sync_mutex_);
  pending_full_sync_.push_back(session_id);
}

void ReplicationManager::RegisterPacketHandlers() {
  auto& network = Engine::network();

  network.SetSessionSetupCallback(
      [this](std::shared_ptr<znet::PeerSession> session) {
        auto handler = std::make_shared<znet::CallbackPacketHandler>();

        handler->AddShared<EntitySpawnPacket>(
            [this](std::shared_ptr<EntitySpawnPacket> packet) {
              PushCommand({ReplicationCommand::kSpawn, packet});
            });

        handler->AddShared<EntityDestroyPacket>(
            [this](std::shared_ptr<EntityDestroyPacket> packet) {
              PushCommand({ReplicationCommand::kDestroy, packet});
            });

        handler->AddShared<EntityStatePacket>(
            [this](std::shared_ptr<EntityStatePacket> packet) {
              PushCommand({ReplicationCommand::kState, packet});
            });

        handler->AddShared<EntityOwnershipPacket>(
            [this](std::shared_ptr<EntityOwnershipPacket> packet) {
              PushCommand({ReplicationCommand::kOwnership, packet});
            });

        handler->AddShared<RpcPacket>(
            [this](std::shared_ptr<RpcPacket> packet) {
              PushCommand({ReplicationCommand::kRpc, packet});
            });

        handler->AddShared<SyncVarUpdatePacket>(
            [this](std::shared_ptr<SyncVarUpdatePacket> packet) {
              PushCommand({ReplicationCommand::kSyncVar, packet});
            });

        handler->AddShared<SceneLoadPacket>(
            [this](std::shared_ptr<SceneLoadPacket> packet) {
              PushCommand({ReplicationCommand::kSceneLoad, packet});
            });

        handler->AddShared<GameRulesPacket>(
            [this](std::shared_ptr<GameRulesPacket> packet) {
              PushCommand({ReplicationCommand::kGameRules, packet});
            });

        session->SetHandler(handler);

        if (Engine::network().is_server()) {
          uint64_t sid = session->id();
          Engine::app().SubmitToMainThread([this, sid]() {
            Engine::network_scene_manager().SyncToSession(sid);
            Engine::network().SendTo(
                sid, std::make_shared<GameRulesPacket>(CurrentRules()),
                kNetworkSendControl);
            QueueFullSyncForSession(sid);
          });
        }
      });
}

uint32_t ReplicationManager::AllocateNetId() {
  return next_net_id_++;
}

}  // namespace wiesel
