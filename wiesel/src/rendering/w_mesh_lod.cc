//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "rendering/w_mesh_lod.h"

#include <meshoptimizer.h>

#include "rendering/w_camera.h"
#include "rendering/w_mesh.h"

namespace wiesel {

namespace {

constexpr size_t kMaxLods = 6;
// Drawing fewer triangles than this is no faster.
constexpr size_t kFewestIndices = 64 * 3;
// A level has to leave out at least this share of the one before.
constexpr float kSmallestStep = 0.2f;
// Relative to the size of the mesh. Such a level is for something a few
// pixels large.
constexpr float kLargestError = 0.2f;

// What besides the shape makes up how a vertex looks, and how much it counts
// next to a position error as large as the mesh.
struct SimplifyAttributes {
  float normal[3];
  float color[3];
  float uv[2];
};

constexpr size_t kAttributeCount = sizeof(SimplifyAttributes) / sizeof(float);
constexpr float kAttributeWeights[kAttributeCount] = {0.5f, 0.5f, 0.5f, 1.0f,
                                                      1.0f, 1.0f, 0.5f, 0.5f};

std::vector<SimplifyAttributes> CollectAttributes(const Mesh& mesh) {
  glm::vec2 uv_min(std::numeric_limits<float>::max());
  glm::vec2 uv_max(std::numeric_limits<float>::lowest());
  for (const Vertex3D& vertex : mesh.vertices) {
    uv_min = glm::min(uv_min, glm::vec2(vertex.uv));
    uv_max = glm::max(uv_max, glm::vec2(vertex.uv));
  }
  // A texture that repeats often must not outweigh the shape.
  const float uv_scale =
      1.0f / std::max({uv_max.x - uv_min.x, uv_max.y - uv_min.y, 1e-6f});

  std::vector<SimplifyAttributes> attributes;
  attributes.reserve(mesh.vertices.size());
  for (const Vertex3D& vertex : mesh.vertices) {
    const glm::vec3 normal = vertex.Normal();
    const glm::vec3 color = vertex.Color();
    const glm::vec2 uv = (glm::vec2(vertex.uv) - uv_min) * uv_scale;
    attributes.push_back({{normal.x, normal.y, normal.z},
                          {color.r, color.g, color.b},
                          {uv.x, uv.y}});
  }
  return attributes;
}

// Vertices where the color or the texture changes from one triangle to the
// next. A line between two colors stays where it is, while the hard edges of
// a faceted mesh may go.
std::vector<unsigned char> ProtectSeams(const Mesh& mesh) {
  const std::vector<Vertex3D>& vertices = mesh.vertices;
  std::vector<unsigned int> first_at(vertices.size());
  meshopt_generatePositionRemap(first_at.data(), &vertices[0].ppos.x,
                                vertices.size(), sizeof(Vertex3D));
  std::vector<unsigned char> flags(vertices.size(), 0);
  for (size_t i = 0; i < vertices.size(); i++) {
    const Vertex3D& first = vertices[first_at[i]];
    if (vertices[i].color != first.color || vertices[i].uv != first.uv) {
      flags[i] = meshopt_SimplifyVertex_Protect;
      flags[first_at[i]] = meshopt_SimplifyVertex_Protect;
    }
  }
  return flags;
}

}  // namespace

LodView MakeLodView(const CameraData& camera, float max_pixel_error) {
  LodView view;
  view.position = camera.position;
  view.pixels_per_unit =
      std::abs(camera.projection[1][1]) * camera.viewport_size.y * 0.5f;
  view.near_plane = camera.near_plane;
  view.perspective = camera.projection[3][3] == 0.0f;
  view.max_pixel_error = max_pixel_error;
  return view;
}

uint32_t SelectLod(const Mesh& mesh, const AABB& bounds, const glm::mat4& model,
                   const LodView& view) {
  if (mesh.lods.empty() || view.max_pixel_error <= 0.0f || !bounds.Valid()) {
    return 0;
  }
  const float scale = std::max({glm::length(glm::vec3(model[0])),
                                glm::length(glm::vec3(model[1])),
                                glm::length(glm::vec3(model[2]))});
  float pixels_per_unit = view.pixels_per_unit * scale;
  if (view.perspective) {
    // As large as the nearest part of the mesh can look.
    const glm::vec3 center(model * glm::vec4(bounds.Center(), 1.0f));
    const float radius = glm::length(bounds.Extents()) * scale;
    pixels_per_unit /= std::max(glm::distance(center, view.position) - radius,
                                view.near_plane);
  }
  uint32_t level = 0;
  while (level < mesh.lods.size() &&
         mesh.lods[level].error * pixels_per_unit <= view.max_pixel_error) {
    level++;
  }
  return level;
}

void OptimizeMesh(Mesh& mesh) {
  if (mesh.indices.empty() || mesh.vertices.empty()) {
    return;
  }
  auto optimize_cache = [&mesh](Index* indices, size_t count) {
    meshopt_optimizeVertexCache(indices, indices, count, mesh.vertices.size());
  };
  optimize_cache(mesh.indices.data(), mesh.indices.size());
  for (const MeshLod& lod : mesh.lods) {
    optimize_cache(
        mesh.lod_indices.data() + lod.first_index - mesh.indices.size(),
        lod.index_count);
  }

  // The coarsest level first, so that its vertices lie together.
  std::vector<Index> all(mesh.lod_indices.rbegin(), mesh.lod_indices.rend());
  all.insert(all.end(), mesh.indices.begin(), mesh.indices.end());
  std::vector<unsigned int> remap(mesh.vertices.size());
  const size_t used = meshopt_optimizeVertexFetchRemap(
      remap.data(), all.data(), all.size(), mesh.vertices.size());
  for (std::vector<Index>* indices : {&mesh.indices, &mesh.lod_indices}) {
    if (!indices->empty()) {
      meshopt_remapIndexBuffer(indices->data(), indices->data(),
                               indices->size(), remap.data());
    }
  }
  std::vector<Vertex3D> vertices(used);
  meshopt_remapVertexBuffer(vertices.data(), mesh.vertices.data(),
                            mesh.vertices.size(), sizeof(Vertex3D),
                            remap.data());
  mesh.vertices = std::move(vertices);
}

void BuildLods(Mesh& mesh) {
  PROFILE_ZONE_SCOPED();
  mesh.lods.clear();
  mesh.lod_indices.clear();
  if (mesh.indices.size() < 2 * kFewestIndices) {
    return;
  }
  const std::vector<SimplifyAttributes> attributes = CollectAttributes(mesh);
  const std::vector<unsigned char> protect = ProtectSeams(mesh);
  const float* positions = &mesh.vertices[0].ppos.x;
  const float size = meshopt_simplifyScale(positions, mesh.vertices.size(),
                                           sizeof(Vertex3D));

  std::vector<Index> simplified(mesh.indices.size());
  size_t previous = mesh.indices.size();
  float previous_error = 0.0f;
  while (mesh.lods.size() < kMaxLods && previous / 2 >= kFewestIndices) {
    // Always from the full mesh, so errors do not add up.
    float error = 0.0f;
    const size_t count = meshopt_simplifyWithAttributes(
        simplified.data(), mesh.indices.data(), mesh.indices.size(), positions,
        mesh.vertices.size(), sizeof(Vertex3D), attributes[0].normal,
        sizeof(SimplifyAttributes), kAttributeWeights, kAttributeCount,
        protect.data(), previous / 6 * 3, kLargestError,
        meshopt_SimplifyPrune | meshopt_SimplifyPermissive, &error);
    if (count == 0 ||
        static_cast<float>(count) >
            static_cast<float>(previous) * (1.0f - kSmallestStep)) {
      break;
    }
    previous_error = std::max(previous_error, error * size);
    mesh.lods.push_back(
        {static_cast<uint32_t>(mesh.indices.size() + mesh.lod_indices.size()),
         static_cast<uint32_t>(count), previous_error});
    mesh.lod_indices.insert(mesh.lod_indices.end(), simplified.begin(),
                            simplified.begin() + static_cast<ptrdiff_t>(count));
    previous = count;
  }
}

}  // namespace wiesel
