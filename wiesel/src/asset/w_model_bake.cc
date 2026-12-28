//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "asset/w_model_bake.h"

#include <meshoptimizer.h>

namespace wiesel {

namespace {

// --- Geometry. The codecs of meshoptimizer make it small and leave data that
// compresses well. ---

void WriteVertices(BakeWriter& writer, const std::vector<Vertex3D>& vertices) {
  std::vector<uint8_t> packed(
      meshopt_encodeVertexBufferBound(vertices.size(), sizeof(Vertex3D)));
  packed.resize(meshopt_encodeVertexBuffer(packed.data(), packed.size(),
                                           vertices.data(), vertices.size(),
                                           sizeof(Vertex3D)));
  writer.Write(static_cast<uint64_t>(vertices.size()));
  writer.Write(packed);
}

bool ReadVertices(BakeReader& reader, std::vector<Vertex3D>& vertices) {
  uint64_t count = 0;
  std::vector<uint8_t> packed;
  reader.Read(count);
  reader.Read(packed);
  if (reader.Failed() || count > std::numeric_limits<uint32_t>::max()) {
    return false;
  }
  vertices.resize(count);
  return meshopt_decodeVertexBuffer(vertices.data(), count, sizeof(Vertex3D),
                                    packed.data(), packed.size()) == 0;
}

void WriteIndices(BakeWriter& writer, const std::vector<Index>& indices,
                  size_t vertex_count) {
  std::vector<uint8_t> packed(
      meshopt_encodeIndexBufferBound(indices.size(), vertex_count));
  packed.resize(meshopt_encodeIndexBuffer(packed.data(), packed.size(),
                                          indices.data(), indices.size()));
  writer.Write(static_cast<uint64_t>(indices.size()));
  writer.Write(packed);
}

bool ReadIndices(BakeReader& reader, std::vector<Index>& indices,
                 size_t vertex_count) {
  uint64_t count = 0;
  std::vector<uint8_t> packed;
  reader.Read(count);
  reader.Read(packed);
  if (reader.Failed() || count > std::numeric_limits<uint32_t>::max()) {
    return false;
  }
  indices.resize(count);
  if (meshopt_decodeIndexBuffer(indices.data(), count, sizeof(Index),
                                packed.data(), packed.size()) != 0) {
    return false;
  }
  return std::ranges::all_of(
      indices, [&](Index index) { return index < vertex_count; });
}

// The material counts as the name the file gives it.
void WriteMesh(BakeWriter& writer, const Mesh& mesh) {
  WriteVertices(writer, mesh.vertices);
  WriteIndices(writer, mesh.indices, mesh.vertices.size());
  WriteIndices(writer, mesh.lod_indices, mesh.vertices.size());
  writer.Write(mesh.lods);
  writer.Write(mesh.bounds.min);
  writer.Write(mesh.bounds.max);
  writer.Write(mesh.node_index);
  writer.Write(mesh.mat->name);
}

bool ReadMesh(BakeReader& reader, Mesh& mesh) {
  if (!ReadVertices(reader, mesh.vertices) ||
      !ReadIndices(reader, mesh.indices, mesh.vertices.size()) ||
      !ReadIndices(reader, mesh.lod_indices, mesh.vertices.size())) {
    return false;
  }
  reader.Read(mesh.lods);
  reader.Read(mesh.bounds.min);
  reader.Read(mesh.bounds.max);
  reader.Read(mesh.node_index);
  reader.Read(mesh.mat->name);
  const uint64_t index_count = mesh.indices.size() + mesh.lod_indices.size();
  return !reader.Failed() &&
         std::ranges::all_of(mesh.lods, [&](const MeshLod& lod) {
           return static_cast<uint64_t>(lod.first_index) + lod.index_count <=
                  index_count;
         });
}

// --- Rig and motions ---

template <typename T>
void WriteOptional(BakeWriter& writer, const std::optional<T>& value) {
  writer.Write(static_cast<uint8_t>(value.has_value()));
  if (value) {
    writer.Write(*value);
  }
}

template <typename T>
void ReadOptional(BakeReader& reader, std::optional<T>& value) {
  uint8_t there = 0;
  reader.Read(there);
  if (there != 0) {
    reader.Read(value.emplace());
  }
}

void WriteIndexByName(BakeWriter& writer,
                      const std::unordered_map<std::string, int32_t>& names) {
  // Sorted, so the same model always gives the same file.
  const std::map<std::string, int32_t> sorted(names.begin(), names.end());
  writer.Write(static_cast<uint64_t>(sorted.size()));
  for (const auto& [name, index] : sorted) {
    writer.Write(name);
    writer.Write(index);
  }
}

void ReadIndexByName(BakeReader& reader,
                     std::unordered_map<std::string, int32_t>& names) {
  const size_t count = reader.ReadCount(sizeof(uint32_t) + sizeof(int32_t));
  for (size_t i = 0; i < count; i++) {
    std::string name;
    int32_t index = -1;
    reader.Read(name);
    reader.Read(index);
    names[std::move(name)] = index;
  }
}

void WriteRig(BakeWriter& writer, const Model& model) {
  writer.Write(static_cast<uint64_t>(model.skeleton.bones.size()));
  for (const BoneInfo& bone : model.skeleton.bones) {
    writer.Write(bone.name);
    writer.Write(bone.parent_index);
    writer.Write(bone.inverse_bind_matrix);
  }
  WriteIndexByName(writer, model.skeleton.bone_name_to_index);

  const NodeHierarchy& hierarchy = model.node_hierarchy;
  writer.Write(static_cast<uint64_t>(hierarchy.nodes.size()));
  for (const NodeInfo& node : hierarchy.nodes) {
    writer.Write(node.name);
    writer.Write(node.parent_index);
    writer.Write(node.local_transform);
    writer.Write(node.mesh_indices);
    writer.Write(node.children);
    writer.Write(node.bone_index);
    WriteOptional(writer, node.reference);
  }
  writer.Write(hierarchy.root_index);
  WriteIndexByName(writer, hierarchy.node_name_to_index);
}

void ReadRig(BakeReader& reader, Model& model) {
  model.skeleton.bones.resize(reader.ReadCount(sizeof(glm::mat4)));
  for (BoneInfo& bone : model.skeleton.bones) {
    reader.Read(bone.name);
    reader.Read(bone.parent_index);
    reader.Read(bone.inverse_bind_matrix);
  }
  ReadIndexByName(reader, model.skeleton.bone_name_to_index);

  NodeHierarchy& hierarchy = model.node_hierarchy;
  hierarchy.nodes.resize(reader.ReadCount(sizeof(glm::mat4)));
  for (NodeInfo& node : hierarchy.nodes) {
    reader.Read(node.name);
    reader.Read(node.parent_index);
    reader.Read(node.local_transform);
    reader.Read(node.mesh_indices);
    reader.Read(node.children);
    reader.Read(node.bone_index);
    ReadOptional(reader, node.reference);
  }
  reader.Read(hierarchy.root_index);
  ReadIndexByName(reader, hierarchy.node_name_to_index);
  hierarchy.IndexPlainNames();
}

void WriteClips(BakeWriter& writer, const std::vector<AnimationClip>& clips) {
  writer.Write(static_cast<uint64_t>(clips.size()));
  for (const AnimationClip& clip : clips) {
    writer.Write(clip.name);
    writer.Write(clip.duration);
    writer.Write(clip.ticks_per_second);
    writer.Write(static_cast<uint64_t>(clip.channels.size()));
    for (const AnimationChannel& channel : clip.channels) {
      writer.Write(channel.node_name);
      WriteOptional(writer, channel.rest);
      writer.Write(channel.position_keys);
      writer.Write(channel.rotation_keys);
      writer.Write(channel.scale_keys);
    }
  }
}

void ReadClips(BakeReader& reader, std::vector<AnimationClip>& clips) {
  clips.resize(reader.ReadCount(sizeof(uint64_t)));
  for (AnimationClip& clip : clips) {
    reader.Read(clip.name);
    reader.Read(clip.duration);
    reader.Read(clip.ticks_per_second);
    clip.channels.resize(reader.ReadCount(sizeof(uint64_t)));
    for (AnimationChannel& channel : clip.channels) {
      reader.Read(channel.node_name);
      ReadOptional(reader, channel.rest);
      reader.Read(channel.position_keys);
      reader.Read(channel.rotation_keys);
      reader.Read(channel.scale_keys);
    }
  }
}

// --- Cameras and lights ---

template <typename T, typename Self>
void VisitCamera(T& io, Self& camera) {
  io(camera.node_name);
  io(camera.fov);
  io(camera.near_plane);
  io(camera.far_plane);
  io(camera.aspect_ratio);
  io(camera.look_at);
  io(camera.up);
}

template <typename T, typename Self>
void VisitLight(T& io, Self& light) {
  io(light.node_name);
  io(light.type);
  io(light.color);
  io(light.intensity);
  io(light.attenuation_constant);
  io(light.attenuation_linear);
  io(light.attenuation_quadratic);
  io(light.inner_cone_angle);
  io(light.outer_cone_angle);
}

}  // namespace

std::vector<uint8_t> SerializeModel(const Model& model) {
  BakeWriter writer;
  auto write = [&writer](const auto& value) { writer.Write(value); };

  writer.Write(static_cast<uint64_t>(model.file_textures.size()));
  for (const ModelTexture& texture : model.file_textures) {
    writer.Write(texture.name);
    writer.Write(static_cast<uint8_t>(texture.embedded));
    writer.Write(static_cast<uint8_t>(texture.is_color));
  }
  writer.Write(static_cast<uint64_t>(model.meshes.size()));
  for (const std::shared_ptr<Mesh>& mesh : model.meshes) {
    WriteMesh(writer, *mesh);
  }
  writer.Write(model.mesh_node_transforms);
  writer.Write(model.bounds.min);
  writer.Write(model.bounds.max);
  writer.Write(static_cast<uint8_t>(model.has_skeleton));
  writer.Write(static_cast<uint8_t>(model.has_animations));
  WriteRig(writer, model);
  WriteClips(writer, model.animation_clips);
  writer.Write(static_cast<uint64_t>(model.imported_cameras.size()));
  for (const Model::ImportedCamera& camera : model.imported_cameras) {
    VisitCamera(write, camera);
  }
  writer.Write(static_cast<uint64_t>(model.imported_lights.size()));
  for (const Model::ImportedLight& light : model.imported_lights) {
    VisitLight(write, light);
  }
  return writer.Take();
}

std::shared_ptr<Model> ParseModel(const std::vector<uint8_t>& data) {
  PROFILE_ZONE_SCOPED();
  BakeReader reader(data);
  auto read = [&reader](auto& value) { reader.Read(value); };
  auto read_flag = [&reader](bool& flag) {
    uint8_t value = 0;
    reader.Read(value);
    flag = value != 0;
  };

  auto model = std::make_shared<Model>();
  model->file_textures.resize(reader.ReadCount(sizeof(uint32_t)));
  for (ModelTexture& texture : model->file_textures) {
    reader.Read(texture.name);
    read_flag(texture.embedded);
    read_flag(texture.is_color);
  }
  model->meshes.resize(reader.ReadCount(sizeof(uint64_t)));
  for (std::shared_ptr<Mesh>& mesh : model->meshes) {
    mesh = std::make_shared<Mesh>();
    if (!ReadMesh(reader, *mesh)) {
      return nullptr;
    }
  }
  reader.Read(model->mesh_node_transforms);
  reader.Read(model->bounds.min);
  reader.Read(model->bounds.max);
  read_flag(model->has_skeleton);
  read_flag(model->has_animations);
  ReadRig(reader, *model);
  ReadClips(reader, model->animation_clips);
  model->imported_cameras.resize(reader.ReadCount(sizeof(uint32_t)));
  for (Model::ImportedCamera& camera : model->imported_cameras) {
    VisitCamera(read, camera);
  }
  model->imported_lights.resize(reader.ReadCount(sizeof(uint32_t)));
  for (Model::ImportedLight& light : model->imported_lights) {
    VisitLight(read, light);
  }
  return reader.Failed() ? nullptr : model;
}

}  // namespace wiesel
