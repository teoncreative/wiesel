
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "physics/w_physics_world.h"

#include <Jolt/Jolt.h>

#include <Jolt/Core/Factory.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyInterface.h>
#include <Jolt/Physics/Body/BodyLockMulti.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/EstimateCollisionResponse.h>
#include <Jolt/Physics/Constraints/DistanceConstraint.h>
#include <Jolt/Physics/Constraints/FixedConstraint.h>
#include <Jolt/Physics/Constraints/HingeConstraint.h>
#include <Jolt/Physics/Constraints/PointConstraint.h>
#include <Jolt/Physics/Constraints/SliderConstraint.h>
#include <Jolt/Physics/Collision/NarrowPhaseQuery.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <Jolt/Physics/Collision/Shape/CapsuleShape.h>
#include <Jolt/Physics/Collision/Shape/HeightFieldShape.h>
#include <Jolt/Physics/Collision/Shape/MeshShape.h>
#include <Jolt/Physics/Collision/Shape/RotatedTranslatedShape.h>
#include <Jolt/Physics/Collision/Shape/ScaledShape.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/PhysicsSettings.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/RegisterTypes.h>

#include "asset/w_asset_manager.h"
#include "behavior/w_behavior.h"
#include "physics/w_collider.h"
#include "physics/w_constraint.h"
#include "physics/w_jolt_convert.h"
#include "physics/w_jolt_layers.h"
#include "physics/w_mesh_collider_asset.h"
#include "physics/w_rigidbody.h"
#include "rendering/w_mesh.h"
#include "networking/w_replication_types.h"
#include "scene/w_components.h"
#include "scene/w_scene.h"
#include "script/mono/w_monobehavior.h"
#include "script/w_scriptmanager.h"
#include "w_engine.h"
#include "math/w_math.h"

JPH_SUPPRESS_WARNINGS

using namespace JPH;
using namespace JPH::literals;

namespace wiesel {

// Jolt global init guard
static bool s_jolt_initialized = false;

static void InitJoltOnce() {
  if (s_jolt_initialized) {
    return;
  }
  JPH::RegisterDefaultAllocator();
  JPH::Factory::sInstance = new JPH::Factory();
  JPH::RegisterTypes();
  s_jolt_initialized = true;
}

static bool IsRemoteNetworkEntity(entt::registry& registry,
                                  entt::entity entity) {
  auto* net_id = registry.try_get<NetworkIdentityComponent>(entity);
  return net_id && net_id->is_remote;
}

// Contact event types
enum class ContactEventType { Added, Persisted, Removed };

struct ContactEvent {
  uint32_t body_id_a;
  uint32_t body_id_b;
  ContactEventType type;
  bool is_sensor;

  // Only meaningful on Added. Jolt has not solved the contact yet at that
  // point, so the impulse is an estimate; it is accurate for two bodies
  // colliding and degrades when several pile up in the same spot, because the
  // estimate does not know about the other contacts.
  float impulse = 0.0f;
  glm::vec3 point{0.0f};
  glm::vec3 normal{0.0f};
};

class WieselContactListener : public JPH::ContactListener {
 public:
  // Track which body IDs are one-way platforms
  std::mutex one_way_mutex_;
  std::set<uint32_t> one_way_bodies_;

  void SetOneWay(uint32_t body_id_raw, bool enabled) {
    std::lock_guard<std::mutex> lock(one_way_mutex_);
    if (enabled) {
      one_way_bodies_.insert(body_id_raw);
    } else {
      one_way_bodies_.erase(body_id_raw);
    }
  }

  ValidateResult OnContactValidate(
      const Body& inBody1, const Body& inBody2, RVec3Arg inBaseOffset,
      const CollideShapeResult& inCollisionResult) override {
    // One-way platform: only allow contact if the other body is above
    // (contact normal points upward from the platform's perspective)
    {
      std::lock_guard<std::mutex> lock(one_way_mutex_);
      bool b1_one_way =
          one_way_bodies_.contains(inBody1.GetID().GetIndexAndSequenceNumber());
      bool b2_one_way =
          one_way_bodies_.contains(inBody2.GetID().GetIndexAndSequenceNumber());
      if (b1_one_way || b2_one_way) {
        // The penetration axis points from body 1 to body 2.
        // For a one-way platform, only accept if the normal has a
        // significant upward component (object is on top).
        Vec3 normal = inCollisionResult.mPenetrationAxis.Normalized();
        // If the one-way body is body1, the normal points from it to body2.
        // Accept only if normal points up (body2 is above body1).
        // If one-way is body2, normal points from body1 to body2,
        // accept only if normal points down (body1 is above body2).
        float up_component = b1_one_way ? normal.GetY() : -normal.GetY();
        if (up_component < 0.3f) {
          return ValidateResult::RejectContact;
        }
      }
    }
    return ValidateResult::AcceptAllContactsForThisBodyPair;
  }

  void OnContactAdded(const Body& inBody1, const Body& inBody2,
                      const ContactManifold& inManifold,
                      ContactSettings& ioSettings) override {
    bool sensor = inBody1.IsSensor() || inBody2.IsSensor();

    ContactEvent event{inBody1.GetID().GetIndexAndSequenceNumber(),
                       inBody2.GetID().GetIndexAndSequenceNumber(),
                       ContactEventType::Added, sensor};

    // Sensors never resolve a collision, so there is no impulse to estimate.
    if (!sensor && inManifold.mRelativeContactPointsOn1.size() > 0) {
      CollisionEstimationResult result;
      EstimateCollisionResponse(inBody1, inBody2, inManifold, result,
                                ioSettings.mCombinedFriction,
                                ioSettings.mCombinedRestitution);

      // The manifold can carry several points; the strongest one is what a
      // damage threshold cares about.
      float max_impulse = 0.0f;
      for (const CollisionEstimationResult::Impulse& impulse :
           result.mImpulses) {
        max_impulse = std::max(max_impulse, impulse.mContactImpulse);
      }
      event.impulse = max_impulse;

      RVec3 point = inManifold.GetWorldSpaceContactPointOn1(0);
      event.point = glm::vec3(static_cast<float>(point.GetX()),
                              static_cast<float>(point.GetY()),
                              static_cast<float>(point.GetZ()));
      event.normal = glm::vec3(inManifold.mWorldSpaceNormal.GetX(),
                               inManifold.mWorldSpaceNormal.GetY(),
                               inManifold.mWorldSpaceNormal.GetZ());
    }

    std::lock_guard<std::mutex> lock(mutex_);
    events_.push_back(event);
  }

  void OnContactPersisted(const Body& inBody1, const Body& inBody2,
                          const ContactManifold& inManifold,
                          ContactSettings& ioSettings) override {
    // We track enter/exit via sets, so persisted is implicitly handled
  }

  void OnContactRemoved(const SubShapeIDPair& inSubShapePair) override {
    // During OnContactRemoved we cannot access bodies, so we just record
    // the body IDs. We determine sensor status from our tracking sets.
    std::lock_guard<std::mutex> lock(mutex_);
    events_.push_back({inSubShapePair.GetBody1ID().GetIndexAndSequenceNumber(),
                       inSubShapePair.GetBody2ID().GetIndexAndSequenceNumber(),
                       ContactEventType::Removed, false});
  }

  std::vector<ContactEvent> SwapEvents() {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<ContactEvent> out;
    out.swap(events_);
    return out;
  }

 private:
  std::mutex mutex_;
  std::vector<ContactEvent> events_;
};

// Constants
static constexpr uint kMaxBodies = 65536;
static constexpr uint kNumBodyMutexes = 0;
static constexpr uint kMaxBodyPairs = 65536;
static constexpr uint kMaxContactConstraints = 16384;

PhysicsWorld::PhysicsWorld(Scene* scene) : scene_(scene) {
  InitJoltOnce();

  temp_allocator_ = new TempAllocatorImpl(32 * 1024 * 1024);
  job_system_ = new JobSystemThreadPool(
      cMaxPhysicsJobs, cMaxPhysicsBarriers,
      static_cast<int>(std::max(1u, std::thread::hardware_concurrency() - 1)));

  bp_layer_interface_ = std::make_unique<BroadPhaseLayerInterfaceImpl>();
  obj_vs_bp_filter_ = std::make_unique<ObjectVsBroadPhaseLayerFilterImpl>();
  obj_layer_pair_filter_ = std::make_unique<ObjectLayerPairFilterImpl>();

  physics_system_ = new PhysicsSystem();
  physics_system_->Init(kMaxBodies, kNumBodyMutexes, kMaxBodyPairs,
                        kMaxContactConstraints, *bp_layer_interface_,
                        *obj_vs_bp_filter_, *obj_layer_pair_filter_);

  physics_system_->SetGravity(Vec3(0.0f, -20.0f, 0.0f));

  contact_listener_ = std::make_unique<WieselContactListener>();
  physics_system_->SetContactListener(contact_listener_.get());
}

PhysicsWorld::~PhysicsWorld() {
  BodyInterface& body_interface = physics_system_->GetBodyInterface();

  // Constraints reference bodies, so they go first.
  for (auto& [entity, data] : constraints_) {
    if (data.constraint) {
      physics_system_->RemoveConstraint(data.constraint);
    }
  }
  constraints_.clear();

  for (auto& [entity, data] : bodies_) {
    BodyID id(data.body_id_raw);
    body_interface.RemoveBody(id);
    body_interface.DestroyBody(id);
  }
  bodies_.clear();

  delete physics_system_;
  delete job_system_;
  delete temp_allocator_;
}

glm::vec3 PhysicsWorld::GetColliderOffset(entt::entity entity) const {
  auto& registry = scene_->GetRegistry();
  if (registry.any_of<BoxColliderComponent>(entity)) {
    return registry.get<BoxColliderComponent>(entity).offset;
  }
  if (registry.any_of<SphereColliderComponent>(entity)) {
    return registry.get<SphereColliderComponent>(entity).offset;
  }
  if (registry.any_of<CapsuleColliderComponent>(entity)) {
    return registry.get<CapsuleColliderComponent>(entity).offset;
  }
  if (registry.any_of<MeshColliderComponent>(entity)) {
    return registry.get<MeshColliderComponent>(entity).offset;
  }
  if (registry.any_of<HeightfieldColliderComponent>(entity)) {
    auto& hf = registry.get<HeightfieldColliderComponent>(entity);
    return glm::vec3(0.0f, (hf.min_height + hf.max_height) * 0.5f, 0.0f);
  }
  return glm::vec3(0.0f);
}

// Wraps a shape in the entity's transform scale, so a collider means the same
// thing as the mesh next to it. Jolt rejects some scales outright, a sphere
// squashed on one axis for instance, and MakeScaleValid picks the nearest one
// it will accept rather than dropping the collider.
static JPH::RefConst<JPH::Shape> ApplyEntityScale(
    const JPH::RefConst<JPH::Shape>& shape, const glm::vec3& scale,
    entt::entity entity) {
  if (!shape || scale == glm::vec3(1.0f)) {
    return shape;
  }

  Vec3 jolt_scale(scale.x, scale.y, scale.z);
  if (!shape->IsValidScale(jolt_scale)) {
    Vec3 fixed = shape->MakeScaleValid(jolt_scale);
    LOG_WARN(
        "Collider on entity {} cannot take scale ({}, {}, {}); using "
        "({}, {}, {}) instead",
        static_cast<uint32_t>(entity), scale.x, scale.y, scale.z,
        fixed.GetX(), fixed.GetY(), fixed.GetZ());
    jolt_scale = fixed;
  }

  auto result = ScaledShapeSettings(shape, jolt_scale).Create();
  if (result.HasError()) {
    return shape;
  }
  return result.Get();
}

// The collider as authored, before the entity's transform scale is applied.
// Scaling happens once in CreateShapeForEntity rather than per collider type,
// which is how a box and a mesh ended up disagreeing about whether scale
// counted at all.
static RefConst<Shape> BuildUnscaledShape(entt::registry& registry,
                                          entt::entity entity);

JPH::Shape* PhysicsWorld::CreateShapeForEntity(entt::entity entity) const {
  auto& registry = scene_->GetRegistry();

  RefConst<Shape> shape = BuildUnscaledShape(registry, entity);
  if (!shape) {
    return nullptr;
  }

  if (registry.any_of<TransformComponent>(entity)) {
    shape = ApplyEntityScale(
        shape, registry.get<TransformComponent>(entity).GetScale(), entity);
  }

  Shape* out = const_cast<Shape*>(shape.GetPtr());
  out->AddRef();
  return out;
}

static RefConst<Shape> BuildUnscaledShape(entt::registry& registry,
                                          entt::entity entity) {
  if (registry.any_of<BoxColliderComponent>(entity)) {
    auto& box = registry.get<BoxColliderComponent>(entity);
    auto result = BoxShapeSettings(ToJolt(box.half_extents)).Create();
    if (result.HasError()) {
      return {};
    }
    return result.Get();
  }

  if (registry.any_of<SphereColliderComponent>(entity)) {
    auto& sphere = registry.get<SphereColliderComponent>(entity);
    auto result = SphereShapeSettings(sphere.radius).Create();
    if (result.HasError()) {
      return {};
    }
    return result.Get();
  }

  if (registry.any_of<CapsuleColliderComponent>(entity)) {
    auto& cap = registry.get<CapsuleColliderComponent>(entity);
    float half_height = cap.height * 0.5f;

    RefConst<Shape> base_shape;
    {
      auto result = CapsuleShapeSettings(half_height, cap.radius).Create();
      if (result.HasError()) {
        return {};
      }
      base_shape = result.Get();
    }

    // Jolt capsules are Y-axis by default. Rotate for X or Z.
    if (cap.axis == CapsuleAxis::X) {
      auto result =
          RotatedTranslatedShapeSettings(
              Vec3::sZero(), Quat::sRotation(Vec3::sAxisZ(), 0.5f * JPH_PI),
              base_shape)
              .Create();
      if (result.HasError()) {
        return {};
      }
      return result.Get();
    }
    if (cap.axis == CapsuleAxis::Z) {
      auto result =
          RotatedTranslatedShapeSettings(
              Vec3::sZero(), Quat::sRotation(Vec3::sAxisX(), 0.5f * JPH_PI),
              base_shape)
              .Create();
      if (result.HasError()) {
        return {};
      }
      return result.Get();
    }

    // Y axis - use directly
    return base_shape;
  }

  if (registry.any_of<MeshColliderComponent>(entity)) {
    auto& mesh_comp = registry.get<MeshColliderComponent>(entity);
    auto& mgr = Engine::asset_manager();

    std::shared_ptr<MeshColliderAssetData> baked;

    if (mesh_comp.collider_handle.IsValid()) {
      if (!mgr.IsLoaded(mesh_comp.collider_handle)) {
        mgr.LoadSync(mesh_comp.collider_handle);
      }
      baked = mgr.Get<MeshColliderAssetData>(mesh_comp.collider_handle);
    }

    // Fallback: extract geometry from MeshRendererComponent
    if ((!baked || !baked->cached_shape) &&
        registry.any_of<MeshRendererComponent>(entity)) {
      auto& mr = registry.get<MeshRendererComponent>(entity);
      if (mr.model_handle.IsValid()) {
        baked = BakeMeshColliderFromModel(mr.model_handle);
      }
    }

    if (!baked || !baked->cached_shape) {
      LOG_WARN(
          "MeshCollider on entity {}: no collider asset and no model to "
          "fall back on",
          static_cast<uint32_t>(entity));
      return {};
    }

    // Retrieve the pre-built Jolt shape from the asset
    return RefConst<Shape>(
        static_cast<const Shape*>(baked->cached_shape.get()));
  }

  if (registry.any_of<HeightfieldColliderComponent>(entity)) {
    auto& hf = registry.get<HeightfieldColliderComponent>(entity);
    if (hf.width < 2 || hf.length < 2 || hf.height_data.empty()) {
      return {};
    }

    HeightFieldShapeSettings settings(
        hf.height_data.data(), Vec3(0.0f, 0.0f, 0.0f),
        Vec3(hf.scale.x, hf.scale.y, hf.scale.z), hf.width);

    auto result = settings.Create();
    if (result.HasError()) {
      return {};
    }
    return result.Get();
  }

  return {};
}

void PhysicsWorld::CreateBody(entt::entity entity) {
  if (bodies_.contains(entity)) {
    return;
  }

  auto& registry = scene_->GetRegistry();

  // A remote entity is simulated by whoever owns it, so this machine never
  // integrates it. It still gets a body, as a kinematic proxy driven by the
  // interpolated snapshots, because otherwise a client predicting its own
  // character would walk straight through every object the host owns.
  bool is_remote = IsRemoteNetworkEntity(registry, entity);

  // Create the collision shape
  Shape* raw_shape = CreateShapeForEntity(entity);
  if (!raw_shape) {
    return;
  }
  RefConst<Shape> shape(raw_shape);
  raw_shape->Release();  // RefConst now owns it

  // Apply collider offset
  glm::vec3 offset = GetColliderOffset(entity);
  if (glm::length(offset) > 0.001f) {
    auto result =
        RotatedTranslatedShapeSettings(ToJolt(offset), Quat::sIdentity(), shape)
            .Create();
    if (!result.HasError()) {
      shape = result.Get();
    }
  }

  // Determine body properties
  const auto [collision_group, is_trigger] = GetColliderKind(registry, entity);

  // Check one-way flag
  bool is_one_way = false;
  if (registry.any_of<BoxColliderComponent>(entity)) {
    is_one_way = registry.get<BoxColliderComponent>(entity).is_one_way;
  } else if (registry.any_of<SphereColliderComponent>(entity)) {
    is_one_way = registry.get<SphereColliderComponent>(entity).is_one_way;
  } else if (registry.any_of<CapsuleColliderComponent>(entity)) {
    is_one_way = registry.get<CapsuleColliderComponent>(entity).is_one_way;
  } else if (registry.any_of<MeshColliderComponent>(entity)) {
    is_one_way = registry.get<MeshColliderComponent>(entity).is_one_way;
  }

  RigidBodyType rb_type = RigidBodyType::Static;
  float mass_val = 1.0f;
  float friction_val = 0.5f;
  float restitution_val = 0.0f;
  float linear_damping_val = 0.0f;
  float angular_damping_val = 0.05f;

  bool force_static = registry.any_of<HeightfieldColliderComponent>(entity) ||
                      registry.any_of<MeshColliderComponent>(entity);

  EMotionQuality motion_quality_val = EMotionQuality::Discrete;

  if (!force_static && registry.any_of<RigidBodyComponent>(entity)) {
    auto& rb = registry.get<RigidBodyComponent>(entity);
    rb_type = rb.type;
    mass_val = rb.mass;
    friction_val = rb.friction;
    restitution_val = rb.restitution;
    linear_damping_val = rb.linear_damping;
    angular_damping_val = rb.angular_damping;
    motion_quality_val = rb.motion_quality == MotionQuality::LinearCast
                             ? EMotionQuality::LinearCast
                             : EMotionQuality::Discrete;
  }

  // Whatever it is on its owner, here it is something the snapshots move.
  if (is_remote && !force_static) {
    rb_type = RigidBodyType::Kinematic;
  }

  // Jolt motion type
  EMotionType motion_type;
  switch (rb_type) {
    case RigidBodyType::Dynamic:
      motion_type = EMotionType::Dynamic;
      break;
    case RigidBodyType::Kinematic:
      motion_type = EMotionType::Kinematic;
      break;
    default:
      motion_type = EMotionType::Static;
      break;
  }

  // Object layer
  ObjectLayer obj_layer = is_trigger
                              ? ObjectLayers::kSensor
                              : ObjectLayerFromCollisionGroup(collision_group);

  // Get initial transform
  auto& tc = registry.get<TransformComponent>(entity);
  glm::quat q = math::EulerToQuat(tc.GetRotation());

  BodyCreationSettings body_settings(
      shape, RVec3(tc.GetPosition().x, tc.GetPosition().y, tc.GetPosition().z),
      ToJoltQuat(q), motion_type, obj_layer);

  body_settings.mIsSensor = is_trigger;
  body_settings.mFriction = friction_val;
  body_settings.mRestitution = restitution_val;
  body_settings.mLinearDamping = linear_damping_val;
  body_settings.mAngularDamping = angular_damping_val;
  body_settings.mMotionQuality = motion_quality_val;
  body_settings.mAllowSleeping = false;

  // What scripts asked for before there was a body.
  if (motion_type != EMotionType::Static &&
      registry.any_of<RigidBodyComponent>(entity)) {
    auto& rb = registry.get<RigidBodyComponent>(entity);
    body_settings.mLinearVelocity = ToJolt(rb.start_linear_velocity);
    body_settings.mAngularVelocity = ToJolt(rb.start_angular_velocity);
  }

  // Mass override for dynamic bodies
  if (motion_type == EMotionType::Dynamic) {
    body_settings.mOverrideMassProperties =
        EOverrideMassProperties::CalculateInertia;
    body_settings.mMassPropertiesOverride.mMass = mass_val;
  }

  // DOF constraints
  if (!force_static && registry.any_of<RigidBodyComponent>(entity)) {
    auto& rb = registry.get<RigidBodyComponent>(entity);
    EAllowedDOFs dofs = EAllowedDOFs::All;
    if (rb.lock_position_x) {
      dofs = dofs & ~EAllowedDOFs::TranslationX;
    }
    if (rb.lock_position_y) {
      dofs = dofs & ~EAllowedDOFs::TranslationY;
    }
    if (rb.lock_position_z) {
      dofs = dofs & ~EAllowedDOFs::TranslationZ;
    }
    if (rb.lock_rotation_x) {
      dofs = dofs & ~EAllowedDOFs::RotationX;
    }
    if (rb.lock_rotation_y) {
      dofs = dofs & ~EAllowedDOFs::RotationY;
    }
    if (rb.lock_rotation_z) {
      dofs = dofs & ~EAllowedDOFs::RotationZ;
    }
    body_settings.mAllowedDOFs = dofs;
  }

  // Create and add the body
  BodyInterface& body_interface = physics_system_->GetBodyInterface();
  BodyID body_id = body_interface.CreateAndAddBody(
      body_settings,
      is_trigger ? EActivation::DontActivate : EActivation::Activate);

  if (body_id.IsInvalid()) {
    LOG_ERROR("Failed to create physics body for entity {}",
              static_cast<uint32_t>(entity));
    return;
  }

  // Store entity handle as user data
  body_interface.SetUserData(
      body_id, static_cast<uint64>(static_cast<uint32_t>(entity)));

  BodyData& data = bodies_[entity];
  data.body_id_raw = body_id.GetIndexAndSequenceNumber();
  data.is_sensor = is_trigger;
  // Seed interpolation from the spawn pose so the first frame blends between
  // two copies of it rather than from the origin.
  data.prev_position = tc.GetPosition();
  data.curr_position = tc.GetPosition();
  data.prev_rotation = q;
  data.curr_rotation = q;
  data.written_position = tc.GetPosition();
  data.written_rotation = tc.GetRotation();

  // Register one-way platform
  if (is_one_way) {
    contact_listener_->SetOneWay(body_id.GetIndexAndSequenceNumber(), true);
  }

  // Update RigidBodyComponent with Jolt handles
  if (registry.any_of<RigidBodyComponent>(entity)) {
    auto& rb = registry.get<RigidBodyComponent>(entity);
    rb.body_id_raw = body_id.GetIndexAndSequenceNumber();
    rb.physics_system_ptr = physics_system_;
    rb.needs_recreate = false;
    if (motion_type == EMotionType::Dynamic) {
      glm::vec3 center = ToGlm(body_interface.GetCenterOfMassPosition(body_id));
      body_interface.AddImpulse(body_id, ToJolt(rb.start_point_impulse));
      body_interface.AddAngularImpulse(
          body_id, ToJolt(rb.start_point_moment -
                          glm::cross(center, rb.start_point_impulse)));
    }
    rb.start_linear_velocity = glm::vec3(0.0f);
    rb.start_angular_velocity = glm::vec3(0.0f);
    rb.start_point_impulse = glm::vec3(0.0f);
    rb.start_point_moment = glm::vec3(0.0f);
  }
}

void PhysicsWorld::DestroyBody(entt::entity entity) {
  auto it = bodies_.find(entity);
  if (it == bodies_.end()) {
    return;
  }

  auto& registry = scene_->GetRegistry();

  // Constraints hold pointers to their bodies, so every constraint touching
  // this body has to go first. That includes ones owned by other entities
  // that reference this one as their target.
  uint32_t dying_body = it->second.body_id_raw;
  DestroyConstraint(entity);
  std::vector<entt::entity> referencing;
  for (auto& [owner, data] : constraints_) {
    if (data.body_a_raw == dying_body || data.body_b_raw == dying_body) {
      referencing.push_back(owner);
    }
  }
  for (entt::entity owner : referencing) {
    DestroyConstraint(owner);
    if (registry.valid(owner) && registry.any_of<ConstraintComponent>(owner)) {
      registry.get<ConstraintComponent>(owner).needs_rebuild = true;
    }
  }

  BodyInterface& body_interface = physics_system_->GetBodyInterface();
  BodyID body_id(it->second.body_id_raw);
  contact_listener_->SetOneWay(it->second.body_id_raw, false);
  body_interface.RemoveBody(body_id);
  body_interface.DestroyBody(body_id);
  bodies_.erase(it);

  // Clean up contact tracking
  std::erase_if(prev_solid_contacts_, [entity](const ContactPair& p) {
    return p.a == entity || p.b == entity;
  });
  std::erase_if(prev_trigger_contacts_, [entity](const ContactPair& p) {
    return p.a == entity || p.b == entity;
  });

  // Clear RigidBodyComponent handles
  if (registry.valid(entity) && registry.any_of<RigidBodyComponent>(entity)) {
    auto& rb = registry.get<RigidBodyComponent>(entity);
    rb.body_id_raw = ~0u;
    rb.physics_system_ptr = nullptr;
  }
}

void PhysicsWorld::RecreateBodyIfNeeded(entt::entity entity) {
  auto& registry = scene_->GetRegistry();
  if (!registry.any_of<RigidBodyComponent>(entity)) {
    return;
  }
  auto& rb = registry.get<RigidBodyComponent>(entity);
  if (!rb.needs_recreate) {
    return;
  }
  DestroyBody(entity);
  CreateBody(entity);
}

void PhysicsWorld::EnsureBodiesExist() {
  PROFILE_ZONE_SCOPED_N("Physics::EnsureBodiesExist");
  auto& registry = scene_->GetRegistry();

  // Check for bodies that need recreation
  for (entt::entity entity : bodies_ | std::views::keys) {
    if (registry.valid(entity)) {
      RecreateBodyIfNeeded(entity);
    }
  }

  // Create bodies for new entities with colliders
  for (entt::entity handle :
       registry.view<TransformComponent, BoxColliderComponent>()) {
    CreateBody(handle);
  }
  for (entt::entity handle :
       registry.view<TransformComponent, SphereColliderComponent>()) {
    CreateBody(handle);
  }
  for (entt::entity handle :
       registry.view<TransformComponent, CapsuleColliderComponent>()) {
    CreateBody(handle);
  }
  for (entt::entity handle :
       registry.view<TransformComponent, MeshColliderComponent>()) {
    CreateBody(handle);
  }
  for (entt::entity handle :
       registry.view<TransformComponent, HeightfieldColliderComponent>()) {
    CreateBody(handle);
  }
}

// Turns a component's spring fields into Jolt settings. A frequency of zero
// leaves the limit hard, which is Jolt's own default.
static JPH::SpringSettings MakeSpringSettings(
    const ConstraintComponent& constraint) {
  JPH::SpringSettings settings;
  settings.mMode = JPH::ESpringMode::FrequencyAndDamping;
  settings.mFrequency = constraint.spring_frequency;
  settings.mDamping = constraint.spring_damping;
  return settings;
}

bool PhysicsWorld::BuildConstraint(entt::entity entity) {
  auto& registry = scene_->GetRegistry();
  auto& constraint = registry.get<ConstraintComponent>(entity);

  // A remote entity's constraints belong to whoever simulates it. Building a
  // local copy would have the solver fighting the snapshots that drive the
  // kinematic proxy, which shows up as a rope that jitters on clients and
  // nowhere else.
  if (IsRemoteNetworkEntity(registry, entity)) {
    return false;
  }

  // This entity's own body has to exist first.
  auto own_it = bodies_.find(entity);
  if (own_it == bodies_.end()) {
    return false;
  }

  // A zero UUID means "constrain to the world" rather than to an entity,
  // which is how one end of a rope gets pinned to a fixed point.
  bool to_world = constraint.target.hi() == 0 && constraint.target.lo() == 0;

  entt::entity target_entity = entt::null;
  uint32_t target_body_raw = ~0u;
  if (!to_world) {
    target_entity = scene_->FindEntityByUUID(constraint.target);
    if (target_entity == entt::null) {
      // The target may simply not have spawned yet; stay pending.
      return false;
    }
    if (target_entity == entity) {
      // A body cannot be constrained to itself, and locking it twice below
      // would not end well.
      return false;
    }
    auto target_it = bodies_.find(target_entity);
    if (target_it == bodies_.end()) {
      return false;
    }
    target_body_raw = target_it->second.body_id_raw;
  }

  const BodyLockInterfaceLocking& lock_interface =
      physics_system_->GetBodyLockInterface();

  // Anchors are authored in each entity's local space, so convert with the
  // current transforms. Doing it here rather than at author time keeps the
  // values independent of where the bodies happen to be at load.
  auto& tc_a = registry.get<TransformComponent>(entity);
  glm::vec3 world_a = ConstraintAnchorToWorld(tc_a, constraint.anchor_a);

  glm::vec3 world_b = constraint.anchor_b;
  if (!to_world) {
    world_b = ConstraintAnchorToWorld(
        registry.get<TransformComponent>(target_entity), constraint.anchor_b);
  }

  glm::quat rot_a = math::EulerToQuat(tc_a.GetRotation());
  glm::vec3 world_axis = glm::normalize(rot_a * constraint.axis);
  if (!std::isfinite(world_axis.x) || glm::length(world_axis) < 0.5f) {
    world_axis = glm::vec3(0.0f, 1.0f, 0.0f);
  }

  JPH::RVec3 point_a(world_a.x, world_a.y, world_a.z);
  JPH::RVec3 point_b(world_b.x, world_b.y, world_b.z);
  JPH::Vec3 jolt_axis(world_axis.x, world_axis.y, world_axis.z);
  JPH::Vec3 normal_axis = jolt_axis.GetNormalizedPerpendicular();

  std::unique_ptr<JPH::TwoBodyConstraintSettings> settings;
  switch (constraint.type) {
    case ConstraintType::Fixed: {
      auto s = std::make_unique<JPH::FixedConstraintSettings>();
      s->mSpace = JPH::EConstraintSpace::WorldSpace;
      s->mPoint1 = point_a;
      s->mPoint2 = point_b;
      settings = std::move(s);
      break;
    }
    case ConstraintType::Point: {
      auto s = std::make_unique<JPH::PointConstraintSettings>();
      s->mSpace = JPH::EConstraintSpace::WorldSpace;
      s->mPoint1 = point_a;
      s->mPoint2 = point_b;
      settings = std::move(s);
      break;
    }
    case ConstraintType::Distance: {
      auto s = std::make_unique<JPH::DistanceConstraintSettings>();
      s->mSpace = JPH::EConstraintSpace::WorldSpace;
      s->mPoint1 = point_a;
      s->mPoint2 = point_b;
      s->mMinDistance = constraint.min_distance;
      s->mMaxDistance = constraint.max_distance;
      s->mLimitsSpringSettings = MakeSpringSettings(constraint);
      settings = std::move(s);
      break;
    }
    case ConstraintType::Hinge: {
      auto s = std::make_unique<JPH::HingeConstraintSettings>();
      s->mSpace = JPH::EConstraintSpace::WorldSpace;
      s->mPoint1 = point_a;
      s->mPoint2 = point_b;
      s->mHingeAxis1 = jolt_axis;
      s->mHingeAxis2 = jolt_axis;
      s->mNormalAxis1 = normal_axis;
      s->mNormalAxis2 = normal_axis;
      s->mLimitsMin = glm::radians(std::clamp(constraint.limit_min, -180.0f,
                                              0.0f));
      s->mLimitsMax = glm::radians(std::clamp(constraint.limit_max, 0.0f,
                                              180.0f));
      s->mLimitsSpringSettings = MakeSpringSettings(constraint);
      settings = std::move(s);
      break;
    }
    case ConstraintType::Slider: {
      auto s = std::make_unique<JPH::SliderConstraintSettings>();
      s->mSpace = JPH::EConstraintSpace::WorldSpace;
      s->mPoint1 = point_a;
      s->mPoint2 = point_b;
      s->mSliderAxis1 = jolt_axis;
      s->mSliderAxis2 = jolt_axis;
      s->mNormalAxis1 = normal_axis;
      s->mNormalAxis2 = normal_axis;
      s->mLimitsMin = constraint.limit_min;
      s->mLimitsMax = constraint.limit_max;
      s->mLimitsSpringSettings = MakeSpringSettings(constraint);
      settings = std::move(s);
      break;
    }
  }

  if (!settings) {
    return false;
  }

  // Both bodies have to be locked to construct the constraint. Taking two
  // BodyLockWrites one inside the other trips Jolt's lock order check and can
  // deadlock against another thread locking the same pair the other way round.
  // BodyLockMultiWrite orders the ids for us, which is what it exists for.
  JPH::Constraint* built = nullptr;
  if (to_world) {
    JPH::BodyLockWrite lock_a(lock_interface,
                              BodyID(own_it->second.body_id_raw));
    if (!lock_a.Succeeded()) {
      return false;
    }
    built = settings->Create(lock_a.GetBody(), JPH::Body::sFixedToWorld);
  } else {
    const BodyID ids[2] = {BodyID(own_it->second.body_id_raw),
                           BodyID(target_body_raw)};
    JPH::BodyLockMultiWrite lock(lock_interface, ids, 2);
    JPH::Body* body_a = lock.GetBody(0);
    JPH::Body* body_b = lock.GetBody(1);
    if (!body_a || !body_b) {
      return false;
    }
    built = settings->Create(*body_a, *body_b);
  }

  if (!built) {
    return false;
  }

  built->SetEnabled(constraint.enabled);
  physics_system_->AddConstraint(built);

  constraint.constraint_ptr = built;
  ConstraintData& data = constraints_[entity];
  data.constraint = built;
  data.body_a_raw = own_it->second.body_id_raw;
  data.body_b_raw = target_body_raw;

  constraint.needs_rebuild = false;
  return true;
}

void PhysicsWorld::DestroyConstraint(entt::entity entity) {
  auto it = constraints_.find(entity);
  if (it == constraints_.end()) {
    return;
  }
  if (it->second.constraint) {
    physics_system_->RemoveConstraint(it->second.constraint);
  }
  // The component's copy of the pointer has to go with it, or a later runtime
  // setter writes through a constraint that no longer exists.
  auto& registry = scene_->GetRegistry();
  if (registry.valid(entity) &&
      registry.any_of<ConstraintComponent>(entity)) {
    registry.get<ConstraintComponent>(entity).constraint_ptr = nullptr;
  }
  constraints_.erase(it);
}

glm::vec3 ConstraintAnchorToWorld(const TransformComponent& transform,
                                  const glm::vec3& anchor) {
  return transform.GetPosition() +
         math::EulerToQuat(transform.GetRotation()) *
             (transform.GetScale() * anchor);
}

glm::vec3 ConstraintAnchorToLocal(const TransformComponent& transform,
                                  const glm::vec3& world_point) {
  glm::vec3 local =
      glm::inverse(math::EulerToQuat(transform.GetRotation())) *
      (world_point - transform.GetPosition());
  glm::vec3 scale = transform.GetScale();
  for (int axis = 0; axis < 3; axis++) {
    // A flattened axis has no anchor that reaches off it.
    local[axis] = std::abs(scale[axis]) > 1e-6f ? local[axis] / scale[axis]
                                                : 0.0f;
  }
  return local;
}

void ConstraintComponent::MeetAnchors(const TransformComponent& own,
                                      const TransformComponent* target) {
  glm::vec3 world_a = ConstraintAnchorToWorld(own, anchor_a);
  // Against the world, anchor B is a world point already.
  anchor_b = target ? ConstraintAnchorToLocal(*target, world_a) : world_a;
  needs_rebuild = true;
}

void ConstraintComponent::ResetAnchorB(const TransformComponent& own,
                                       const TransformComponent* target) {
  if (type == ConstraintType::Distance && target) {
    anchor_b = glm::vec3(0.0f);
    needs_rebuild = true;
    return;
  }
  MeetAnchors(own, target);
}

void ConstraintComponent::SetDistanceRuntime(float min, float max) {
  min_distance = min;
  max_distance = max;

  if (!constraint_ptr || type != ConstraintType::Distance) {
    needs_rebuild = true;
    return;
  }
  // Jolt asserts on an inverted range rather than clamping it.
  if (min > max) {
    std::swap(min, max);
  }
  static_cast<JPH::DistanceConstraint*>(constraint_ptr)->SetDistance(min, max);
}

void PhysicsWorld::SetSolverIterations(int velocity_steps,
                                       int position_steps) {
  velocity_steps_ = std::max(1, velocity_steps);
  position_steps_ = std::max(0, position_steps);

  JPH::PhysicsSettings settings = physics_system_->GetPhysicsSettings();
  settings.mNumVelocitySteps = static_cast<uint>(velocity_steps_);
  settings.mNumPositionSteps = static_cast<uint>(position_steps_);
  physics_system_->SetPhysicsSettings(settings);
}

void PhysicsWorld::EnsureConstraintsExist() {
  PROFILE_ZONE_SCOPED_N("Physics::EnsureConstraints");
  auto& registry = scene_->GetRegistry();

  // Drop constraints whose entity or component went away.
  std::vector<entt::entity> stale;
  for (auto& [entity, data] : constraints_) {
    if (!registry.valid(entity) ||
        !registry.any_of<ConstraintComponent>(entity)) {
      stale.push_back(entity);
      continue;
    }
    // A body recreated underneath the constraint invalidates it, because Jolt
    // holds body pointers rather than IDs.
    auto own_it = bodies_.find(entity);
    if (own_it == bodies_.end() ||
        own_it->second.body_id_raw != data.body_a_raw) {
      stale.push_back(entity);
      continue;
    }
    if (data.body_b_raw != ~0u) {
      auto& constraint = registry.get<ConstraintComponent>(entity);
      entt::entity target = scene_->FindEntityByUUID(constraint.target);
      auto target_it = target == entt::null ? bodies_.end()
                                            : bodies_.find(target);
      if (target_it == bodies_.end() ||
          target_it->second.body_id_raw != data.body_b_raw) {
        stale.push_back(entity);
      }
    }
  }
  for (entt::entity entity : stale) {
    DestroyConstraint(entity);
    if (registry.valid(entity) &&
        registry.any_of<ConstraintComponent>(entity)) {
      registry.get<ConstraintComponent>(entity).needs_rebuild = true;
    }
  }

  // Build or rebuild.
  for (entt::entity entity : registry.view<ConstraintComponent>()) {
    auto& constraint = registry.get<ConstraintComponent>(entity);
    if (constraint.broken) {
      continue;
    }
    bool exists = constraints_.contains(entity);
    if (exists && !constraint.needs_rebuild) {
      // Enable/disable is cheap enough to apply without a rebuild.
      constraints_[entity].constraint->SetEnabled(constraint.enabled);
      continue;
    }
    if (exists) {
      DestroyConstraint(entity);
    }
    BuildConstraint(entity);
  }
}

void PhysicsWorld::BreakOverloadedConstraints() {
  PROFILE_ZONE_SCOPED_N("Physics::BreakConstraints");
  auto& registry = scene_->GetRegistry();

  std::vector<entt::entity> broken;
  for (auto& [entity, data] : constraints_) {
    if (!registry.valid(entity) ||
        !registry.any_of<ConstraintComponent>(entity)) {
      continue;
    }
    auto& constraint = registry.get<ConstraintComponent>(entity);
    if (constraint.break_force <= 0.0f || !data.constraint) {
      continue;
    }

    // Lambda is an accumulated impulse over the step, so convert to a force
    // to compare against a threshold expressed in newtons.
    float lambda = 0.0f;
    switch (constraint.type) {
      case ConstraintType::Fixed:
        lambda = static_cast<JPH::FixedConstraint*>(data.constraint)
                     ->GetTotalLambdaPosition()
                     .Length();
        break;
      case ConstraintType::Point:
        lambda = static_cast<JPH::PointConstraint*>(data.constraint)
                     ->GetTotalLambdaPosition()
                     .Length();
        break;
      case ConstraintType::Distance:
        lambda = std::abs(static_cast<JPH::DistanceConstraint*>(data.constraint)
                              ->GetTotalLambdaPosition());
        break;
      case ConstraintType::Hinge:
        lambda = static_cast<JPH::HingeConstraint*>(data.constraint)
                     ->GetTotalLambdaPosition()
                     .Length();
        break;
      case ConstraintType::Slider:
        lambda = static_cast<JPH::SliderConstraint*>(data.constraint)
                     ->GetTotalLambdaPosition()
                     .Length();
        break;
    }

    float force = lambda / fixed_time_step_;
    if (force > constraint.break_force) {
      constraint.broken = true;
      broken.push_back(entity);
    }
  }

  for (entt::entity entity : broken) {
    DestroyConstraint(entity);
    LOG_DEBUG("Constraint on entity {} broke",
              static_cast<uint32_t>(entity));
  }
}

void PhysicsWorld::SetFixedTimeStep(float step) {
  // A zero or negative step would never drain the accumulator.
  if (step < 0.0001f) {
    LOG_WARN("Ignoring fixed time step {}, must be at least 0.0001", step);
    return;
  }
  fixed_time_step_ = step;
}

void PhysicsWorld::SetMaxStepsPerFrame(int steps) {
  if (steps < 1) {
    LOG_WARN("Ignoring max steps per frame {}, must be at least 1", steps);
    return;
  }
  max_steps_per_frame_ = steps;
}

void PhysicsWorld::Update(float delta_time) {
  PROFILE_ZONE_SCOPED_N("Physics::Update")

  accumulator_ += delta_time;
  int steps = 0;
  while (accumulator_ >= fixed_time_step_ && steps < max_steps_per_frame_) {
    accumulator_ -= fixed_time_step_;
    steps++;
  }

  // Game code only runs once per frame, so its transform changes are pushed
  // once, before stepping, rather than repeated for every substep.
  SyncTransformsFromECS(static_cast<float>(steps) * fixed_time_step_);

  for (int i = 0; i < steps; i++) {
    StepOnce();
  }

  // Hit the cap: drop the backlog instead of carrying it into the next frame,
  // where it would ask for even more steps.
  if (accumulator_ >= fixed_time_step_) {
    accumulator_ = 0.0f;
  }

  interpolation_alpha_ = accumulator_ / fixed_time_step_;
  InterpolateTransformsToECS();

  // Once per frame rather than per substep, so a script never sees the same
  // collision reported twice in one frame.
  DetectContacts();
}

void PhysicsWorld::StepOnce() {
  PROFILE_ZONE_SCOPED_N("Physics::StepOnce")
  physics_system_->Update(fixed_time_step_, 1, temp_allocator_, job_system_);
  CaptureBodyPoses();
  // Checked per step rather than per frame: the lambdas are per-step values,
  // and a constraint that survives to the end of the frame would otherwise
  // hide a spike that happened inside it.
  BreakOverloadedConstraints();
}

void PhysicsWorld::SyncTransformsFromECS(float duration) {
  PROFILE_ZONE_SCOPED_N("Physics::SyncFromECS");
  auto& registry = scene_->GetRegistry();
  BodyInterface& body_interface = physics_system_->GetBodyInterface();

  for (auto& [entity, data] : bodies_) {
    if (!registry.valid(entity)) {
      continue;
    }

    BodyID body_id(data.body_id_raw);

    // For dynamic bodies, only sync if game code moved the entity. The dirty
    // flag cannot answer that: interpolation writes to the transform every
    // frame, so it is always set. Comparing against the pose we last wrote
    // does answer it, since anything else that differs came from elsewhere.
    if (!data.is_sensor && registry.any_of<RigidBodyComponent>(entity)) {
      auto& rb = registry.get<RigidBodyComponent>(entity);
      if (rb.type == RigidBodyType::Dynamic) {
        auto& tc = registry.get<TransformComponent>(entity);
        if (tc.GetPosition() == data.written_position &&
            tc.GetRotation() == data.written_rotation) {
          continue;
        }
      }
    }

    auto& tc = registry.get<TransformComponent>(entity);
    glm::quat q = math::EulerToQuat(tc.GetRotation());

    EActivation activation =
        data.is_sensor ? EActivation::DontActivate : EActivation::Activate;

    // A kinematic body is moved, not teleported. SetPositionAndRotation makes
    // it appear at the target with no velocity, so anything dynamic touching
    // it is deeply penetrated and then ejected, and anything resting on it
    // gets no surface velocity to ride. Snapshots move remote proxies every
    // tick, which turns that into continuous jitter and a character that
    // throws itself around. MoveKinematic gives Jolt a velocity that arrives
    // at the target at the end of this frame's steps instead, so contacts
    // resolve normally. It takes all of the steps: arriving in the first one
    // would hit whatever is in the way several times as hard at a low frame
    // rate, and carry on past the target in the others.
    bool kinematic = false;
    if (!data.is_sensor && registry.any_of<RigidBodyComponent>(entity)) {
      kinematic = registry.get<RigidBodyComponent>(entity).type ==
                  RigidBodyType::Kinematic;
    }

    // Beyond a step's worth of travel it is a teleport rather than motion, and
    // sweeping there would mean an absurd velocity for one step.
    constexpr float kKinematicTeleportDistance = 5.0f;
    if (kinematic &&
        glm::distance(tc.GetPosition(), data.written_position) <
            kKinematicTeleportDistance) {
      // Without a step nothing moves. The way so far adds to the next frame's.
      if (duration <= 0.0f) {
        continue;
      }
      body_interface.MoveKinematic(
          body_id,
          RVec3(tc.GetPosition().x, tc.GetPosition().y, tc.GetPosition().z),
          ToJoltQuat(q), duration);
    } else {
      body_interface.SetPositionAndRotation(
          body_id,
          RVec3(tc.GetPosition().x, tc.GetPosition().y, tc.GetPosition().z),
          ToJoltQuat(q), activation);
    }

    // Collapse the interpolation state onto the new pose. Without this the
    // next frame would blend from wherever the body used to be, so a teleport
    // would be rendered as a fast slide across the gap.
    data.prev_position = tc.GetPosition();
    data.curr_position = tc.GetPosition();
    data.prev_rotation = q;
    data.curr_rotation = q;
    data.written_position = tc.GetPosition();
    data.written_rotation = tc.GetRotation();
  }
}

void PhysicsWorld::CaptureBodyPoses() {
  PROFILE_ZONE_SCOPED_N("Physics::CaptureBodyPoses");
  auto& registry = scene_->GetRegistry();
  BodyInterface& body_interface = physics_system_->GetBodyInterface();

  for (auto& [entity, data] : bodies_) {
    if (data.is_sensor) {
      continue;
    }
    if (!registry.valid(entity)) {
      continue;
    }
    if (!registry.any_of<RigidBodyComponent>(entity)) {
      continue;
    }
    if (registry.get<RigidBodyComponent>(entity).type !=
        RigidBodyType::Dynamic) {
      continue;
    }

    BodyID body_id(data.body_id_raw);
    RVec3 pos;
    Quat rot;
    body_interface.GetPositionAndRotation(body_id, pos, rot);

    data.prev_position = data.curr_position;
    data.prev_rotation = data.curr_rotation;
    data.curr_position = glm::vec3(static_cast<float>(pos.GetX()),
                                   static_cast<float>(pos.GetY()),
                                   static_cast<float>(pos.GetZ()));
    data.curr_rotation = ToGlmQuat(rot);
  }
}

void PhysicsWorld::InterpolateTransformsToECS() {
  PROFILE_ZONE_SCOPED_N("Physics::InterpolateToECS");
  auto& registry = scene_->GetRegistry();

  for (auto& [entity, data] : bodies_) {
    if (data.is_sensor) {
      continue;
    }
    if (!registry.valid(entity)) {
      continue;
    }
    if (!registry.any_of<RigidBodyComponent>(entity)) {
      continue;
    }

    auto& rb = registry.get<RigidBodyComponent>(entity);
    if (rb.type != RigidBodyType::Dynamic) {
      continue;
    }

    auto& tc = registry.get<TransformComponent>(entity);
    tc.SetPosition(glm::mix(data.prev_position, data.curr_position,
                            interpolation_alpha_));

    bool skip_rotation =
        rb.lock_rotation_x && rb.lock_rotation_y && rb.lock_rotation_z;
    if (!skip_rotation) {
      // Slerp the quaternions rather than lerping euler angles, which would
      // take the wrong path across the 180 degree wrap.
      glm::quat blended =
          glm::slerp(data.prev_rotation, data.curr_rotation,
                     interpolation_alpha_);
      tc.SetRotation(math::QuatToEuler(blended));
    }
    tc.MarkChanged();

    // Record exactly what landed in the ECS, so next frame can tell our own
    // write apart from one made by game code.
    data.written_position = tc.GetPosition();
    data.written_rotation = tc.GetRotation();
  }
}

void PhysicsWorld::DetectContacts() {
  PROFILE_ZONE_SCOPED_N("Physics::DetectContacts");
  auto& registry = scene_->GetRegistry();

  // Helper: resolve body ID to entity
  BodyInterface& body_interface = physics_system_->GetBodyInterface();
  auto body_id_to_entity = [&](uint32_t id_raw) -> entt::entity {
    BodyID bid(id_raw);
    if (bid.IsInvalid()) {
      return entt::null;
    }
    uint64 user_data = body_interface.GetUserData(bid);
    return static_cast<entt::entity>(static_cast<uint32_t>(user_data));
  };

  // Invoke a callback on every behavior of an entity, native and scripted
  // alike. The callbacks are declared on IBehavior and MonoBehavior forwards
  // them into C#, so this needs no knowledge of which kind it is holding.
  auto invoke = [&](entt::entity entity, entt::entity other,
                    void (IBehavior::*method)(Entity)) {
    if (!registry.valid(entity)) {
      return;
    }
    if (!registry.any_of<BehaviorsComponent>(entity)) {
      return;
    }
    Entity other_entity(other, scene_);
    auto& behaviors = registry.get<BehaviorsComponent>(entity);
    for (auto& [name, behavior] : behaviors.behaviors_) {
      if (!behavior || !behavior->IsEnabled()) {
        continue;
      }
      (behavior.get()->*method)(other_entity);
    }
  };

  // Process buffered contact events
  auto events = contact_listener_->SwapEvents();

  std::set<ContactPair> current_solid = prev_solid_contacts_;
  std::set<ContactPair> current_trigger = prev_trigger_contacts_;

  // Contact data for pairs that started touching this frame, so the Enter
  // dispatch below can report it. Keyed by pair because dispatch works on the
  // set difference rather than on the events themselves.
  struct ContactInfo {
    float impulse = 0.0f;
    glm::vec3 point{0.0f};
    glm::vec3 normal{0.0f};
  };
  std::map<ContactPair, ContactInfo> contact_info;

  for (auto& event : events) {
    entt::entity ea = body_id_to_entity(event.body_id_a);
    entt::entity eb = body_id_to_entity(event.body_id_b);
    if (ea == entt::null || eb == entt::null) {
      continue;
    }

    ContactPair pair(ea, eb);
    bool is_sensor = event.is_sensor;

    // Several substeps can report the same pair in one frame. Keep the
    // hardest hit, which is what a damage threshold should see.
    if (event.type == ContactEventType::Added && !is_sensor) {
      ContactInfo& info = contact_info[pair];
      if (event.impulse >= info.impulse) {
        info.impulse = event.impulse;
        info.point = event.point;
        // Jolt's normal points from its body 1 toward its body 2. ContactPair
        // sorts its two entities, so that ordering does not survive; store the
        // normal oriented from pair.a toward pair.b instead.
        info.normal = (pair.a == ea) ? event.normal : -event.normal;
      }
    }

    // For removed events, check if the pair was in sensor or solid tracking
    if (event.type == ContactEventType::Removed) {
      if (current_trigger.contains(pair)) {
        is_sensor = true;
      }
    }

    if (event.type == ContactEventType::Added) {
      if (is_sensor) {
        current_trigger.insert(pair);
      } else {
        current_solid.insert(pair);
      }
    } else if (event.type == ContactEventType::Removed) {
      if (is_sensor) {
        current_trigger.erase(pair);
      } else {
        current_solid.erase(pair);
      }
    }
  }

  // Invoke the contact-carrying overload on every MonoBehavior of an entity.
  auto invoke_contact = [&](entt::entity entity, entt::entity other,
                            const ContactInfo& info) {
    if (!registry.valid(entity)) {
      return;
    }
    if (!registry.any_of<BehaviorsComponent>(entity)) {
      return;
    }
    Entity other_entity(other, scene_);
    auto& behaviors = registry.get<BehaviorsComponent>(entity);
    for (auto& [name, behavior] : behaviors.behaviors_) {
      if (!behavior || !behavior->IsEnabled()) {
        continue;
      }
      behavior->OnCollisionEnterContact(other_entity, info.point, info.normal,
                                        info.impulse);
    }
  };

  // Dispatch solid callbacks
  for (auto& pair : current_solid) {
    if (!prev_solid_contacts_.contains(pair)) {
      invoke(pair.a, pair.b, &IBehavior::OnCollisionEnter);
      invoke(pair.b, pair.a, &IBehavior::OnCollisionEnter);

      auto info_it = contact_info.find(pair);
      const ContactInfo info =
          info_it != contact_info.end() ? info_it->second : ContactInfo{};
      // The normal points from body a toward body b, so flip it for the
      // second entity: each side sees the direction it was pushed.
      ContactInfo flipped = info;
      flipped.normal = -info.normal;
      invoke_contact(pair.a, pair.b, info);
      invoke_contact(pair.b, pair.a, flipped);
    }
  }
  for (auto& pair : current_solid) {
    if (prev_solid_contacts_.contains(pair)) {
      invoke(pair.a, pair.b, &IBehavior::OnCollisionStay);
      invoke(pair.b, pair.a, &IBehavior::OnCollisionStay);
    }
  }
  for (auto& pair : prev_solid_contacts_) {
    if (!current_solid.contains(pair)) {
      invoke(pair.a, pair.b, &IBehavior::OnCollisionExit);
      invoke(pair.b, pair.a, &IBehavior::OnCollisionExit);
    }
  }

  // Dispatch trigger callbacks
  for (auto& pair : current_trigger) {
    if (!prev_trigger_contacts_.contains(pair)) {
      invoke(pair.a, pair.b, &IBehavior::OnTriggerEnter);
      invoke(pair.b, pair.a, &IBehavior::OnTriggerEnter);
    }
  }
  for (auto& pair : current_trigger) {
    if (prev_trigger_contacts_.contains(pair)) {
      invoke(pair.a, pair.b, &IBehavior::OnTriggerStay);
      invoke(pair.b, pair.a, &IBehavior::OnTriggerStay);
    }
  }
  for (auto& pair : prev_trigger_contacts_) {
    if (!current_trigger.contains(pair)) {
      invoke(pair.a, pair.b, &IBehavior::OnTriggerExit);
      invoke(pair.b, pair.a, &IBehavior::OnTriggerExit);
    }
  }

  prev_solid_contacts_ = std::move(current_solid);
  prev_trigger_contacts_ = std::move(current_trigger);
}

namespace {

// Lets a ray hit everything but one entity, and with a mask only bodies of
// its groups.
class RayFilter : public BodyFilter {
 public:
  RayFilter(const entt::registry& registry, entt::entity ignore,
            std::optional<uint16_t> mask)
      : registry_(registry), ignore_(ignore), mask_(mask) {}

  bool ShouldCollideLocked(const Body& body) const override {
    auto entity =
        static_cast<entt::entity>(static_cast<uint32_t>(body.GetUserData()));
    if (ignore_ != entt::null && entity == ignore_) {
      return false;
    }
    if (!mask_) {
      return true;
    }
    return !body.IsSensor() &&
           (GetColliderKind(registry_, entity).collision_group & *mask_) != 0;
  }

 private:
  const entt::registry& registry_;
  entt::entity ignore_;
  std::optional<uint16_t> mask_;
};

}  // namespace

bool PhysicsWorld::Raycast(const glm::vec3& from, const glm::vec3& to,
                           RaycastHit& hit, entt::entity ignore) const {
  return CastRay(from, to, hit, ignore, std::nullopt);
}

bool PhysicsWorld::Raycast(const glm::vec3& from, const glm::vec3& to,
                           RaycastHit& hit, entt::entity ignore,
                           uint16_t collision_mask) const {
  return CastRay(from, to, hit, ignore, collision_mask);
}

bool PhysicsWorld::CastRay(const glm::vec3& from, const glm::vec3& to,
                           RaycastHit& hit, entt::entity ignore,
                           std::optional<uint16_t> mask) const {
  glm::vec3 direction = to - from;
  float length = glm::length(direction);
  if (length < 0.0001f) {
    return false;
  }

  RRayCast ray(RVec3(from.x, from.y, from.z), ToJolt(direction));
  RayFilter body_filter(scene_->GetRegistry(), ignore, mask);

  RayCastResult result;
  bool has_hit = physics_system_->GetNarrowPhaseQuery().CastRay(
      ray, result, {}, {}, body_filter);

  if (!has_hit) {
    return false;
  }

  BodyInterface& body_interface = physics_system_->GetBodyInterfaceNoLock();
  BodyID hit_body_id = result.mBodyID;

  uint64 user_data = body_interface.GetUserData(hit_body_id);
  hit.entity = static_cast<entt::entity>(static_cast<uint32_t>(user_data));

  // Compute hit point
  RVec3 hit_point = ray.GetPointOnRay(result.mFraction);
  hit.point = glm::vec3(static_cast<float>(hit_point.GetX()),
                        static_cast<float>(hit_point.GetY()),
                        static_cast<float>(hit_point.GetZ()));

  // Get hit normal
  BodyLockRead lock(physics_system_->GetBodyLockInterface(), hit_body_id);
  if (lock.Succeeded()) {
    Vec3 normal = lock.GetBody().GetWorldSpaceSurfaceNormal(result.mSubShapeID2,
                                                            hit_point);
    hit.normal = ToGlm(normal);
  }

  hit.distance = result.mFraction * length;
  return true;
}

std::vector<entt::entity> PhysicsWorld::OverlapBox(
    const glm::vec3& center, const glm::vec3& half_extents) const {
  BoxShapeSettings settings(ToJolt(half_extents));
  auto shape_result = settings.Create();
  if (shape_result.HasError()) {
    return {};
  }

  class EntityCollector : public CollideShapeCollector {
   public:
    const PhysicsSystem* system;
    std::vector<entt::entity> results;

    void AddHit(const CollideShapeResult& inResult) override {
      BodyID body_id = inResult.mBodyID2;
      uint64 user_data = system->GetBodyInterfaceNoLock().GetUserData(body_id);
      results.push_back(
          static_cast<entt::entity>(static_cast<uint32_t>(user_data)));
    }
  };

  EntityCollector collector;
  collector.system = physics_system_;

  RMat44 transform = RMat44::sTranslation(RVec3(center.x, center.y, center.z));
  CollideShapeSettings collide_settings;

  physics_system_->GetNarrowPhaseQuery().CollideShape(
      shape_result.Get().GetPtr(), Vec3::sReplicate(1.0f), transform,
      collide_settings, RVec3(center.x, center.y, center.z), collector);

  return collector.results;
}

std::vector<entt::entity> PhysicsWorld::OverlapSphere(const glm::vec3& center,
                                                      float radius) const {
  SphereShapeSettings settings(radius);
  auto shape_result = settings.Create();
  if (shape_result.HasError()) {
    return {};
  }

  class EntityCollector : public CollideShapeCollector {
   public:
    const PhysicsSystem* system;
    std::vector<entt::entity> results;

    void AddHit(const CollideShapeResult& inResult) override {
      BodyID body_id = inResult.mBodyID2;
      uint64 user_data = system->GetBodyInterfaceNoLock().GetUserData(body_id);
      results.push_back(
          static_cast<entt::entity>(static_cast<uint32_t>(user_data)));
    }
  };

  EntityCollector collector;
  collector.system = physics_system_;

  RMat44 transform = RMat44::sTranslation(RVec3(center.x, center.y, center.z));
  CollideShapeSettings collide_settings;

  physics_system_->GetNarrowPhaseQuery().CollideShape(
      shape_result.Get().GetPtr(), Vec3::sReplicate(1.0f), transform,
      collide_settings, RVec3(center.x, center.y, center.z), collector);

  return collector.results;
}

void PhysicsWorld::SetGravity(const glm::vec3& gravity) {
  physics_system_->SetGravity(ToJolt(gravity));
}

glm::vec3 PhysicsWorld::GetGravity() const {
  return ToGlm(physics_system_->GetGravity());
}

}  // namespace wiesel
