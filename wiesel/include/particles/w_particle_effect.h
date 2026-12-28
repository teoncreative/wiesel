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

#include <cstdint>
#include <glm/glm.hpp>
#include <vector>

#include "asset/w_asset_handle.h"
#include "particles/w_particle_curve.h"

// Data for a .wparticle asset. Plain settings grouped in modules; the
// simulation lives in ParticleEmitter and reads these live, so edits show up
// on running emitters. Angles are in degrees.

namespace wiesel {

enum class ParticleSpace : uint8_t {
  Local = 0,  // particles follow the emitter
  World = 1,  // particles stay where they were emitted
};

enum class ParticleStopAction : uint8_t {
  None = 0,
  DestroyEntity = 1,  // remove the owning entity once the effect has finished
};

struct ParticleMainModule {
  float duration = 5.0f;
  bool looping = true;
  // Looping only: start as if the effect had already run one full cycle.
  bool prewarm = false;
  float start_delay = 0.0f;
  ParticleValue start_lifetime = ParticleValue::Constant(2.0f);
  ParticleValue start_speed = ParticleValue::Constant(2.0f);
  ParticleValue start_size = ParticleValue::Constant(0.25f);
  ParticleValue start_rotation = ParticleValue::Constant(0.0f);
  ParticleColor start_color = ParticleColor::Constant(glm::vec4(1.0f));
  // Multiplies scene gravity.
  float gravity_modifier = 0.0f;
  ParticleSpace simulation_space = ParticleSpace::Local;
  float simulation_speed = 1.0f;
  uint32_t max_particles = 1000;
  // 0 picks a new seed on every play.
  uint32_t random_seed = 0;
  ParticleStopAction stop_action = ParticleStopAction::None;
};

struct ParticleBurst {
  float time = 0.0f;  // seconds from the start of a cycle
  ParticleValue count = ParticleValue::Constant(20.0f);
  // Repeats within one cycle. 0 repeats until the cycle ends.
  int32_t cycles = 1;
  float interval = 0.1f;
  float probability = 1.0f;
};

struct ParticleEmissionModule {
  bool enabled = true;
  ParticleValue rate_over_time = ParticleValue::Constant(10.0f);
  // Particles per unit the emitter moves. World space only.
  ParticleValue rate_over_distance = ParticleValue::Constant(0.0f);
  std::vector<ParticleBurst> bursts;
};

enum class ParticleShapeType : uint8_t {
  Point = 0,
  Sphere = 1,
  Hemisphere = 2,
  Cone = 3,
  Box = 4,
  Circle = 5,
  Edge = 6,
};

// Where particles spawn and which way they head. Shapes are built around +Y:
// an unrotated cone or hemisphere emits upwards.
struct ParticleShapeModule {
  bool enabled = true;
  ParticleShapeType type = ParticleShapeType::Cone;
  float radius = 0.5f;
  // 0 emits from the surface only, 1 from the whole volume.
  float radius_thickness = 1.0f;
  float angle = 25.0f;  // cone half angle
  float arc = 360.0f;   // cone and circle sweep
  glm::vec3 box_size{1.0f};
  glm::vec3 position{0.0f};
  glm::vec3 rotation{0.0f};
  glm::vec3 scale{1.0f};
  // 0 keeps the shape's direction, 1 replaces it with a random one.
  float randomize_direction = 0.0f;
  // 0 keeps the shape's direction, 1 points straight out from the center.
  float spherize_direction = 0.0f;
};

struct ParticleVelocityModule {
  bool enabled = false;
  ParticleValue x = ParticleValue::Constant(0.0f);
  ParticleValue y = ParticleValue::Constant(0.0f);
  ParticleValue z = ParticleValue::Constant(0.0f);
  ParticleSpace space = ParticleSpace::Local;
  // Speed away from the spawn origin.
  ParticleValue radial = ParticleValue::Constant(0.0f);
  ParticleValue speed_multiplier = ParticleValue::Constant(1.0f);
};

struct ParticleForceModule {
  bool enabled = false;
  ParticleValue x = ParticleValue::Constant(0.0f);
  ParticleValue y = ParticleValue::Constant(0.0f);
  ParticleValue z = ParticleValue::Constant(0.0f);
  ParticleSpace space = ParticleSpace::World;
};

struct ParticleDragModule {
  bool enabled = false;
  ParticleValue drag = ParticleValue::Constant(1.0f);
  bool multiply_by_size = false;
  // 0 disables the limit.
  float speed_limit = 0.0f;
  // Share of the excess speed removed per second, 0..1.
  float limit_dampen = 0.5f;
};

struct ParticleColorOverLifetimeModule {
  bool enabled = false;
  ParticleColor color = ParticleColor::Gradient(
      glm::vec4(1.0f), glm::vec4(1.0f, 1.0f, 1.0f, 0.0f));
};

struct ParticleSizeOverLifetimeModule {
  bool enabled = false;
  ParticleValue size = ParticleValue::Curve(1.0f, 0.0f);
};

struct ParticleRotationOverLifetimeModule {
  bool enabled = false;
  ParticleValue angular_velocity = ParticleValue::Constant(45.0f);
};

struct ParticleNoiseModule {
  bool enabled = false;
  ParticleValue strength = ParticleValue::Constant(1.0f);
  float frequency = 0.5f;
  float scroll_speed = 0.0f;
  int32_t octaves = 1;  // 1..4
  float octave_multiplier = 0.5f;
  float octave_scale = 2.0f;
};

enum class ParticleCollisionMode : uint8_t {
  World = 0,  // physics raycasts
  Plane = 1,  // one horizontal plane, no physics needed
};

struct ParticleCollisionModule {
  bool enabled = false;
  ParticleCollisionMode mode = ParticleCollisionMode::World;
  float plane_height = 0.0f;  // world Y, Plane mode
  float bounce = 0.4f;
  // Share of speed lost on contact, 0..1.
  float dampen = 0.2f;
  // Share of total lifetime lost on contact. 1 kills on contact.
  float lifetime_loss = 0.0f;
  // Collision radius as a share of the particle's half size.
  float radius_scale = 0.5f;
  // Particles slower than this after a bounce are killed. 0 disables.
  float min_kill_speed = 0.0f;
  uint16_t collision_mask = 0xFFFF;
};

enum class ParticleSubEmitterTrigger : uint8_t {
  Birth = 0,
  Death = 1,
  Collision = 2,
};

struct ParticleSubEmitter {
  ParticleSubEmitterTrigger trigger = ParticleSubEmitterTrigger::Death;
  AssetHandle effect;
  uint32_t count = 5;
  float probability = 1.0f;
  // Share of the parent particle's velocity added to the spawned ones.
  float inherit_velocity = 0.0f;
  bool inherit_color = false;
};

struct ParticleSubEmitterModule {
  bool enabled = false;
  std::vector<ParticleSubEmitter> emitters;
};

struct ParticleTextureSheetModule {
  bool enabled = false;
  int32_t tiles_x = 1;
  int32_t tiles_y = 1;
  // Animate along one row instead of the whole sheet.
  bool single_row = false;
  bool random_row = true;
  int32_t row = 0;
  // Normalized position in the animation over the particle's life.
  ParticleValue frame_over_time = ParticleValue::Curve(0.0f, 1.0f);
  // Frame offset picked at spawn.
  ParticleValue start_frame = ParticleValue::Constant(0.0f);
  float cycles = 1.0f;
};

struct ParticleTrailModule {
  bool enabled = false;
  // Share of particles that get a trail.
  float ratio = 1.0f;
  // Seconds a trail point lives.
  ParticleValue lifetime = ParticleValue::Constant(0.5f);
  float min_vertex_distance = 0.1f;
  int32_t max_points = 24;  // per trail
  // Trails vanish with their particle instead of fading out.
  bool die_with_particle = false;
  bool size_affects_width = true;
  bool inherit_particle_color = true;
  // Head to tail.
  ParticleValue width_over_trail = ParticleValue::Curve(1.0f, 0.0f);
  ParticleColor color_over_trail = ParticleColor::Gradient(
      glm::vec4(1.0f), glm::vec4(1.0f, 1.0f, 1.0f, 0.0f));
  // Empty falls back to the renderer texture.
  AssetHandle texture;
};

// Lets particles shine on what is around them, in their color and as bright
// as their alpha. These lights cast no shadows.
struct ParticleLightModule {
  bool enabled = false;
  // Share of particles that shine.
  float ratio = 1.0f;
  int32_t max_lights = 8;  // per emitter
  float range = 4.0f;      // how far one shines
  // Times the size of the particle.
  bool size_affects_range = false;
  float intensity = 1.0f;
};

enum class ParticleBlendMode : uint8_t {
  Alpha = 0,
  Additive = 1,
  Premultiplied = 2,  // texture color already multiplied by its alpha
};

enum class ParticleRenderMode : uint8_t {
  Billboard = 0,            // faces the camera
  StretchedBillboard = 1,   // faces the camera, stretched along velocity
  HorizontalBillboard = 2,  // flat on the XZ plane
  VerticalBillboard = 3,    // upright, turns around Y to face the camera
  None = 4,                 // trails only
  Mesh = 5,                 // an instance of a mesh, lit like any other
};

// What a mesh particle's rotation turns it around.
enum class ParticleMeshAxis : uint8_t {
  Random = 0,  // each particle gets its own axis: tumbling debris
  Custom = 1,  // ParticleRendererModule::mesh_axis for all of them
};

enum class ParticleSortMode : uint8_t {
  None = 0,
  Distance = 1,  // back to front
  OldestFirst = 2,
  YoungestFirst = 3,
};

struct ParticleRendererModule {
  // Empty uses a built-in soft dot.
  AssetHandle texture;
  ParticleBlendMode blend_mode = ParticleBlendMode::Alpha;
  ParticleRenderMode render_mode = ParticleRenderMode::Billboard;
  ParticleSortMode sort_mode = ParticleSortMode::None;
  // Stretched billboards: length as a multiple of size, plus extra length
  // per unit of speed.
  float length_scale = 2.0f;
  float speed_scale = 0.0f;
  // Fade out over this distance where particles meet geometry. 0 disables.
  float soft_distance = 0.0f;
  // Share of the color, 0 to 1, that particles and their trails send to
  // bloom in its selective mode (RendererOptions::bloom_selective). In the
  // plain mode they glow by brightness and this is not read. Mesh particles
  // glow through their material's surface shader instead.
  float glow = 0.0f;

  // Mesh mode. Particles draw in the scene's mesh passes with this mesh and
  // material, so they are lit, cast shadows and ignore the blend mode. Size
  // is the scale and the color tints the material.
  AssetHandle mesh_model;
  int32_t mesh_index = 0;
  // Empty draws with the mesh's own material.
  AssetHandle mesh_material;
  ParticleMeshAxis mesh_axis_mode = ParticleMeshAxis::Random;
  glm::vec3 mesh_axis{0.0f, 1.0f, 0.0f};
  bool mesh_shadows = true;
};

struct ParticleEffectData {
  ParticleMainModule main;
  ParticleEmissionModule emission;
  ParticleShapeModule shape;
  ParticleVelocityModule velocity;
  ParticleForceModule force;
  ParticleDragModule drag;
  ParticleColorOverLifetimeModule color_over_lifetime;
  ParticleSizeOverLifetimeModule size_over_lifetime;
  ParticleRotationOverLifetimeModule rotation_over_lifetime;
  ParticleNoiseModule noise;
  ParticleCollisionModule collision;
  ParticleSubEmitterModule sub_emitters;
  ParticleTextureSheetModule texture_sheet;
  ParticleTrailModule trails;
  ParticleLightModule lights;
  ParticleRendererModule renderer;

  // Every asset this effect references.
  std::vector<AssetHandle> CollectDependencies() const;
};

}  // namespace wiesel
