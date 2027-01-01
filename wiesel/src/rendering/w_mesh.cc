
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "rendering/w_mesh.h"

#include "rendering/w_renderer.h"
#include "w_engine.h"

namespace wiesel {

Mesh::Mesh() {
  mat = std::make_shared<Material>();
  allocated_ = false;
}

Mesh::Mesh(const std::vector<Vertex3D>& vertices,
           const std::vector<Index>& indices)
    : vertices(vertices), indices(indices) {
  mat = std::make_shared<Material>();
  allocated_ = false;
}

Mesh::~Mesh() {
  Deallocate();
}

void Mesh::Allocate() {
  if (allocated_) {
    Deallocate();
  }
  // Headless there is nothing to draw with. The vertices stay, for
  // colliders and bounds.
  auto renderer = Engine::renderer();
  if (!renderer || released_) {
    return;
  }

  vertex_buffer = renderer->CreateVertexBuffer("Mesh::vertex_buffer", vertices);
  std::vector<Index> all_indices = indices;
  all_indices.insert(all_indices.end(), lod_indices.begin(), lod_indices.end());
  index_buffer = renderer->CreateIndexBuffer("Mesh::index_buffer",
                                             std::move(all_indices));
  allocated_ = true;
}

void Mesh::ReleaseGeometry() {
  if (!allocated_ || released_) {
    return;
  }
  vertex_count_ = VertexCount();
  index_count_ = IndexCount();
  released_ = true;
  // Assigning {} would keep the memory.
  std::vector<Vertex3D>().swap(vertices);
  std::vector<Index>().swap(indices);
  std::vector<Index>().swap(lod_indices);
}

void Mesh::ComputeBounds() {
  bounds = {};
  for (auto& v : vertices) {
    bounds.Expand(v.ppos);
  }
}

void Mesh::Deallocate() {
  if (!allocated_) {
    return;
  }
  vertex_buffer = nullptr;
  index_buffer = nullptr;
  allocated_ = false;
}

std::vector<float> Model::FindBoneReach() const {
  // A vertex stays as far from its bones as it is, however they move.
  std::vector<float> reach(skeleton.bones.size(), -1.0f);
  for (const std::shared_ptr<Mesh>& mesh : meshes) {
    for (const Vertex3D& vertex : mesh->vertices) {
      for (int i = 0; i < WIESEL_MAX_BONE_INFLUENCE; i++) {
        const int bone = vertex.bone_indices[i];
        if (bone >= 0 && static_cast<size_t>(bone) < reach.size() &&
            vertex.bone_weights[i] > 0.0f) {
          const glm::vec3 inside(skeleton.bones[bone].inverse_bind_matrix *
                                 glm::vec4(vertex.ppos, 1.0f));
          reach[bone] = std::max(reach[bone], glm::length(inside));
        }
      }
    }
  }
  return reach;
}

}  // namespace wiesel
