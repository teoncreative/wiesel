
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

#include <assimp/cimport.h>
#include <assimp/postprocess.h>
#include <assimp/scene.h>

#include <assimp/Importer.hpp>

#include "animation/w_animation.h"
#include "asset/w_asset_handle.h"
#include "math/w_aabb.h"
#include "rendering/w_buffer.h"
#include "rendering/w_descriptor.h"
#include "rendering/w_material.h"
#include "rendering/w_mesh_lod.h"
#include "rendering/w_texture.h"
#include "util/w_logger.h"
#include "w_pch.h"

namespace wiesel {

struct Mesh {
  Mesh();
  Mesh(const std::vector<Vertex3D>& vertices,
       const std::vector<Index>& indices);
  ~Mesh();

  void Allocate();
  void Deallocate();
  void ComputeBounds();

  // Gives up the vertices and indices here once the GPU has them, which halves
  // the memory of a mesh. LoadModelGeometry reads them again.
  void ReleaseGeometry();

  uint32_t VertexCount() const {
    return released_ ? vertex_count_ : static_cast<uint32_t>(vertices.size());
  }
  uint32_t IndexCount() const {
    return released_ ? index_count_ : static_cast<uint32_t>(indices.size());
  }

  // The triangles to draw for a level, see SelectLod.
  MeshLod GetLod(uint32_t level) const {
    return level == 0 ? MeshLod{0, IndexCount(), 0.0f} : lods[level - 1];
  }

  // Empty after ReleaseGeometry.
  std::vector<Vertex3D> vertices;
  std::vector<Index> indices;
  // The simplified versions, from fine to coarse, and their indices, which
  // follow `indices` in the index buffer. Everything but drawing uses the
  // full mesh.
  std::vector<MeshLod> lods;
  std::vector<Index> lod_indices;
  AABB bounds;
  std::string model_path;
  std::shared_ptr<Material> mat;  // cached material pointer (set during import)
  AssetHandle material_handle;    // asset handle for this mesh's material
  int32_t node_index = -1;  // which node in the hierarchy this mesh belongs to

  // Shared GPU geometry (created once, used by all entities referencing this mesh)
  std::shared_ptr<MemoryBuffer> vertex_buffer;
  std::shared_ptr<IndexBuffer> index_buffer;

  bool allocated_;

 private:
  bool released_ = false;
  uint32_t vertex_count_ = 0;
  uint32_t index_count_ = 0;
};

// A texture the file of a model asks for.
struct ModelTexture {
  std::string name;  // as in its AssetLinks
  bool embedded = false;
  bool is_color = false;

  bool operator==(const ModelTexture&) const = default;
};

struct Model {
  Model() = default;
  ~Model() = default;

  std::vector<std::shared_ptr<Mesh>> meshes;
  std::string model_path;
  std::string textures_path;
  std::vector<ModelTexture> file_textures;

  // Pre-computed world transform per mesh (from node hierarchy)
  // Used for static models to position each mesh correctly
  std::vector<glm::mat4> mesh_node_transforms;

  // Animation data (shared across all entities using this model)
  Skeleton skeleton;
  NodeHierarchy node_hierarchy;
  std::vector<AnimationClip> animation_clips;
  // How far from each bone its vertices are, -1 for one without any.
  std::vector<float> bone_reach;
  bool has_skeleton = false;
  bool has_animations = false;

  // Cameras and lights from the imported scene (e.g. FBX)
  struct ImportedCamera {
    std::string node_name;  // matches a node in the hierarchy
    float fov = 60.0f;      // vertical FOV in degrees
    float near_plane = 0.1f;
    float far_plane = 1000.0f;
    float aspect_ratio = 0.0f;       // 0 = auto
    glm::vec3 look_at = {0, 0, -1};  // camera look direction (local)
    glm::vec3 up = {0, 1, 0};        // camera up vector (local)
  };

  struct ImportedLight {
    enum class Type { Directional, Point, Spot };
    std::string node_name;
    Type type = Type::Point;
    glm::vec3 color = {1, 1, 1};
    float intensity = 1.0f;
    // Point/spot
    float attenuation_constant = 1.0f;
    float attenuation_linear = 0.0f;
    float attenuation_quadratic = 0.0f;
    // Spot
    float inner_cone_angle = 0.0f;
    float outer_cone_angle = 0.0f;
  };

  std::vector<ImportedCamera> imported_cameras;
  std::vector<ImportedLight> imported_lights;

  AABB bounds;

  void ComputeBounds() {
    bounds = {};
    for (size_t i = 0; i < meshes.size(); i++) {
      meshes[i]->ComputeBounds();
      // Apply per-mesh node transform so bounds are in model space
      if (!has_skeleton && i < mesh_node_transforms.size()) {
        bounds.Expand(meshes[i]->bounds.Transformed(mesh_node_transforms[i]));
      } else {
        bounds.Expand(meshes[i]->bounds);
      }
    }
  }

  std::vector<float> FindBoneReach() const;

  // Extract collision geometry with per-mesh node transforms applied. Needs a
  // model with its geometry, see LoadModelGeometry.
  // Outputs positions and triangle indices suitable for physics or debug wireframe.
  void GetCollisionGeometry(std::vector<glm::vec3>& out_vertices,
                            std::vector<Index>& out_indices) const {
    uint32_t vertex_offset = 0;
    for (size_t mi = 0; mi < meshes.size(); mi++) {
      auto& mesh = meshes[mi];
      glm::mat4 node_xform = glm::mat4(1.0f);
      if (!has_skeleton && mi < mesh_node_transforms.size()) {
        node_xform = mesh_node_transforms[mi];
      }
      for (auto& v : mesh->vertices) {
        out_vertices.push_back(glm::vec3(node_xform * glm::vec4(v.ppos, 1.0f)));
      }
      for (size_t i = 0; i + 2 < mesh->indices.size(); i += 3) {
        out_indices.push_back(vertex_offset + mesh->indices[i]);
        out_indices.push_back(vertex_offset + mesh->indices[i + 1]);
        out_indices.push_back(vertex_offset + mesh->indices[i + 2]);
      }
      vertex_offset += static_cast<uint32_t>(mesh->vertices.size());
    }
  }

  // Compute mesh_node_transforms from node hierarchy (call after ProcessNode)
  void ComputeMeshNodeTransforms() {
    mesh_node_transforms.resize(meshes.size(), glm::mat4(1.0f));
    for (size_t i = 0; i < meshes.size(); i++) {
      int32_t ni = meshes[i]->node_index;
      if (ni >= 0) {
        mesh_node_transforms[i] =
            node_hierarchy.GetWorldTransformExcludingRoot(ni);
      }
    }
  }
};

}  // namespace wiesel
