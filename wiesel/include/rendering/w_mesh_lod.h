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

#include "math/w_aabb.h"
#include "w_pch.h"

namespace wiesel {

struct CameraData;
struct Mesh;

// A mesh with fewer triangles over the same vertices.
struct MeshLod {
  uint32_t first_index = 0;  // in the index buffer of the mesh
  uint32_t index_count = 0;
  // How far it is from the full mesh, in units of the mesh. What it changes
  // in color and shading counts as well.
  float error = 0.0f;
};

// How a view sees sizes, to tell which level of a mesh is good enough.
struct LodView {
  glm::vec3 position = glm::vec3(0.0f);
  // Of something one unit long, for a perspective view one unit away.
  float pixels_per_unit = 0.0f;
  float near_plane = 0.01f;
  bool perspective = true;
  // RendererOptions::lod_pixel_error
  float max_pixel_error = 0.0f;
};

LodView MakeLodView(const CameraData& camera, float max_pixel_error);

// The coarsest level of a mesh that looks like the full one in the view.
// Level 0 is the full mesh, level n is lods[n - 1]. `bounds` is what the mesh
// fills before `model` places it.
uint32_t SelectLod(const Mesh& mesh, const AABB& bounds, const glm::mat4& model,
                   const LodView& view);

// Puts triangles and vertices in an order the GPU likes. They stay the same
// ones.
void OptimizeMesh(Mesh& mesh);

// Makes the levels of detail of a mesh, each with about half the triangles of
// the one before. Small meshes get none.
void BuildLods(Mesh& mesh);

}  // namespace wiesel
