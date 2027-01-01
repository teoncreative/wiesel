//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include <random>

#include "asset/w_asset_properties.h"
#include "asset/w_bake_cache.h"
#include "asset/w_model_bake.h"
#include "asset/w_texture_loader.h"
#include "game/w_asset_reduction.h"
#include "rendering/w_mesh.h"
#include "rendering/w_mesh_lod.h"
#include "rendering/w_texture_image.h"
#include "w_import_folder.h"
#include "w_test.h"

using namespace wiesel;

namespace {

// A smooth picture with a different value in every channel.
std::vector<uint8_t> Gradient(uint32_t width, uint32_t height,
                              uint8_t alpha = 255) {
  std::vector<uint8_t> pixels;
  for (uint32_t y = 0; y < height; y++) {
    for (uint32_t x = 0; x < width; x++) {
      pixels.push_back(static_cast<uint8_t>(x * 255 / width));
      pixels.push_back(static_cast<uint8_t>(y * 255 / height));
      pixels.push_back(static_cast<uint8_t>(255 - x * 255 / width));
      pixels.push_back(alpha);
    }
  }
  return pixels;
}

int LargestDifference(const std::vector<uint8_t>& a, const uint8_t* b) {
  int largest = 0;
  for (size_t i = 0; i < a.size(); i++) {
    largest = std::max(largest, std::abs(a[i] - b[i]));
  }
  return largest;
}

using ColorOf = std::function<glm::vec3(const glm::vec3&)>;

glm::vec3 White(const glm::vec3&) {
  return glm::vec3(1.0f);
}

// A ball with a radius of 1. Faceted, no two triangles share a vertex.
std::shared_ptr<Mesh> MakeBall(int rings, bool faceted,
                               const ColorOf& color = White) {
  auto mesh = std::make_shared<Mesh>();
  auto at = [&](int ring, int segment) {
    const float down = glm::pi<float>() * static_cast<float>(ring) /
                       static_cast<float>(rings);
    const float around = glm::two_pi<float>() * static_cast<float>(segment) /
                         static_cast<float>(rings * 2);
    return glm::vec3(std::sin(down) * std::cos(around), std::cos(down),
                     std::sin(down) * std::sin(around));
  };
  std::map<std::pair<int, int>, Index> shared;
  auto add = [&](const std::array<std::pair<int, int>, 3>& corners) {
    std::array<glm::vec3, 3> p;
    for (int i = 0; i < 3; i++) {
      p[i] = at(corners[i].first, corners[i].second % (rings * 2));
    }
    const glm::vec3 cross = glm::cross(p[1] - p[0], p[2] - p[0]);
    if (glm::length(cross) < 1e-9f) {
      return;
    }
    for (int i = 0; i < 3; i++) {
      const std::pair<int, int> key = {corners[i].first,
                                       corners[i].second % (rings * 2)};
      auto known = shared.find(key);
      if (!faceted && known != shared.end()) {
        mesh->indices.push_back(known->second);
        continue;
      }
      Vertex3D vertex{};
      vertex.ppos = p[i];
      vertex.SetNormal(faceted ? glm::normalize(cross) : p[i]);
      vertex.SetColor(color((p[0] + p[1] + p[2]) / 3.0f));
      shared[key] = static_cast<Index>(mesh->vertices.size());
      mesh->indices.push_back(static_cast<Index>(mesh->vertices.size()));
      mesh->vertices.push_back(vertex);
    }
  };
  for (int ring = 0; ring < rings; ring++) {
    for (int segment = 0; segment < rings * 2; segment++) {
      add({{{ring, segment}, {ring + 1, segment}, {ring + 1, segment + 1}}});
      add({{{ring, segment}, {ring + 1, segment + 1}, {ring, segment + 1}}});
    }
  }
  mesh->ComputeBounds();
  return mesh;
}

LodView ViewFrom(float distance, float max_pixel_error) {
  LodView view;
  view.position = {0.0f, 0.0f, -distance};
  view.pixels_per_unit = 1000.0f;
  view.max_pixel_error = max_pixel_error;
  return view;
}

}  // namespace

// --- Textures ---

WIESEL_TEST(BakedTextureHasEveryMipLevel) {
  const std::vector<uint8_t> pixels = Gradient(100, 37);
  const TextureImage image = BuildTextureImage(pixels.data(), 100, 37, {});
  EXPECT_TRUE(image.format == TextureImage::Format::kBc7);
  EXPECT_TRUE(image.levels.size() == 7);
  EXPECT_TRUE(image.levels[1].width == 50 && image.levels[1].height == 18);
  EXPECT_TRUE(image.levels.back().width == 1 &&
              image.levels.back().height == 1);
  EXPECT_TRUE(image.levels[0].size == 25 * 10 * 16);

  TextureImageOptions single;
  single.mipmaps = false;
  EXPECT_TRUE(BuildTextureImage(pixels.data(), 100, 37, single).levels.size() ==
              1);
}

WIESEL_TEST(CompressedTextureLooksLikeTheFile) {
  const std::vector<uint8_t> pixels = Gradient(128, 60);
  const TextureImage plain =
      Decompress(BuildTextureImage(pixels.data(), 128, 60, {}));
  EXPECT_TRUE(plain.format == TextureImage::Format::kRgba8);
  EXPECT_TRUE(LargestDifference(pixels, plain.data.data()) <= 6);
}

WIESEL_TEST(UncompressedTextureKeepsEveryPixel) {
  const std::vector<uint8_t> pixels = Gradient(33, 9, 128);
  TextureImageOptions options;
  options.compress = false;
  const TextureImage image = BuildTextureImage(pixels.data(), 33, 9, options);
  EXPECT_TRUE(LargestDifference(pixels, image.data.data()) == 0);
  EXPECT_TRUE(image.has_semi_transparency);
}

WIESEL_TEST(MipLevelsAverageColorsAsLight) {
  // Black and white by turns, half the light of white.
  std::vector<uint8_t> pixels;
  for (int i = 0; i < 64 * 64; i++) {
    const uint8_t value = (i + i / 64) % 2 == 0 ? 255 : 0;
    pixels.insert(pixels.end(), {value, value, value, 255});
  }
  TextureImageOptions options;
  options.compress = false;
  TextureImage image = BuildTextureImage(pixels.data(), 64, 64, options);
  EXPECT_NEAR(image.data[image.levels[1].offset], 188, 1);
  options.srgb = false;
  image = BuildTextureImage(pixels.data(), 64, 64, options);
  EXPECT_NEAR(image.data[image.levels[1].offset], 128, 1);
}

WIESEL_TEST(DataInAlphaStaysApartFromTheOtherChannels) {
  // Red only where alpha is 0. As coverage that red is not there.
  std::vector<uint8_t> pixels;
  for (int i = 0; i < 64; i++) {
    const bool there = i % 2 == 0;
    pixels.insert(pixels.end(), {static_cast<uint8_t>(there ? 0 : 200), 0, 0,
                                 static_cast<uint8_t>(there ? 255 : 0)});
  }
  TextureImageOptions options;
  options.compress = false;
  options.srgb = false;
  TextureImage image = BuildTextureImage(pixels.data(), 8, 8, options);
  EXPECT_NEAR(image.data[image.levels[1].offset], 0, 1);
  options.alpha_is_coverage = false;
  image = BuildTextureImage(pixels.data(), 8, 8, options);
  EXPECT_NEAR(image.data[image.levels[1].offset], 100, 1);
}

WIESEL_TEST(TextureQualityLeavesOutTheLargestLevels) {
  const std::vector<uint8_t> pixels = Gradient(256, 64);
  const TextureImage image = BuildTextureImage(pixels.data(), 256, 64, {});
  EXPECT_TRUE(image.FirstLevel(0) == 0);
  EXPECT_TRUE(image.FirstLevel(2) == 2);
  // Nothing is left to see below 32 pixels.
  EXPECT_TRUE(image.FirstLevel(9) == 3);

  TextureImageOptions single;
  single.mipmaps = false;
  EXPECT_TRUE(BuildTextureImage(pixels.data(), 256, 64, single)
                  .FirstLevel(2) == 0);
}

WIESEL_TEST(ReducedTextureStartsWithASmallerLevel) {
  const std::vector<uint8_t> pixels = Gradient(256, 64);
  const TextureImage full = BuildTextureImage(pixels.data(), 256, 64, {});
  TextureImage image = full;
  EXPECT_TRUE(!ReduceTexture(image, 0) && !ReduceTexture(image, 256));
  EXPECT_TRUE(ReduceTexture(image, 100));
  EXPECT_TRUE(image.Width() == 64 && image.Height() == 16);
  EXPECT_TRUE(image.levels.size() == full.levels.size() - 2);
  EXPECT_TRUE(image.data.size() < full.data.size() / 8);

  std::optional<TextureImage> back = TextureImage::Parse(image.Serialize());
  EXPECT_TRUE(back && back->left_out.levels == 2);
  for (size_t i = 0; i < back->levels.size(); i++) {
    const TextureImage::Level& level = back->levels[i];
    const TextureImage::Level& before = full.levels[i + 2];
    EXPECT_TRUE(level.width == before.width && level.size == before.size);
    EXPECT_TRUE(std::memcmp(back->data.data() + level.offset,
                            full.data.data() + before.offset,
                            level.size) == 0);
  }
  EXPECT_TRUE(back->PictureSize() == glm::uvec2(256, 64));
  // A lower quality does not take the same levels away again.
  EXPECT_TRUE(back->FirstLevel(2) == 0);
  EXPECT_TRUE(back->FirstLevel(3) == 1);
}

WIESEL_TEST(BrokenTextureDataIsRefused) {
  const std::vector<uint8_t> pixels = Gradient(16, 16);
  const TextureImage image = BuildTextureImage(pixels.data(), 16, 16, {});
  std::vector<uint8_t> data = image.Serialize();
  std::optional<TextureImage> parsed = TextureImage::Parse(data);
  EXPECT_TRUE(parsed.has_value());
  EXPECT_TRUE(parsed->data == image.data);
  data.resize(data.size() - 1);
  EXPECT_TRUE(!TextureImage::Parse(data));
  EXPECT_TRUE(!TextureImage::Parse({}));
}

WIESEL_TEST(CompressionFollowsTheProperties) {
  TextureAssetProperties properties;
  EXPECT_TRUE(BakeOptions(properties, 512, 512).compress);
  EXPECT_TRUE(!BakeOptions(properties, 256, 1).compress);
  properties.asset_type = TextureAssetType::Sprite;
  EXPECT_TRUE(!BakeOptions(properties, 512, 512).compress);
  properties.compression = TextureCompression::On;
  EXPECT_TRUE(BakeOptions(properties, 512, 512).compress);
  properties = {};
  properties.filter_mode = TextureFilterMode::Nearest;
  EXPECT_TRUE(!BakeOptions(properties, 512, 512).compress);
}

// --- Cache ---

WIESEL_TEST(BakedDataIsGoodUntilItsSourceChanges) {
  ImportFolder folder("bake/assets");
  BakeCache::MountFor(folder.root);
  EXPECT_TRUE(BakeCache::IsWritable());
  folder.Write("a.bin", "one");
  folder.Write("b.bin", "beside");
  const AssetHandle handle = AssetHandle::Generate();
  const BakeKey key{1, 42};
  const std::vector<uint8_t> data(1000, 7);
  EXPECT_TRUE(!BakeCache::Load(handle, key));
  EXPECT_TRUE(
      BakeCache::Store(handle, key, {"app://a.bin", "app://b.bin"}, data));
  EXPECT_TRUE(BakeCache::Has(handle));
  EXPECT_TRUE(BakeCache::Load(handle, key) == data);

  // Another version or other settings.
  EXPECT_TRUE(!BakeCache::Load(handle, {2, 42}));
  EXPECT_TRUE(!BakeCache::Load(handle, {1, 43}));

  // Written again with the same content, as a checkout does.
  const auto later = std::filesystem::last_write_time(folder.root / "a.bin") +
                     std::chrono::seconds(5);
  std::filesystem::last_write_time(folder.root / "a.bin", later);
  EXPECT_TRUE(BakeCache::Load(handle, key) == data);

  // The same size, but another content.
  folder.Write("b.bin", "BESIDE");
  std::filesystem::last_write_time(folder.root / "b.bin", later);
  EXPECT_TRUE(!BakeCache::Load(handle, key));

  std::filesystem::remove_all(folder.root.parent_path() / "cache");
}

WIESEL_TEST(BrokenCacheFileIsBakedAgain) {
  ImportFolder folder("broken/assets");
  BakeCache::MountFor(folder.root);
  folder.Write("a.bin", "one");
  const AssetHandle handle = AssetHandle::Generate();
  EXPECT_TRUE(BakeCache::Store(handle, {}, {"app://a.bin"},
                               std::vector<uint8_t>(5000, 1)));
  const std::filesystem::path file =
      folder.root.parent_path() / "cache" / (handle.ToString() + ".wbake");
  EXPECT_TRUE(std::filesystem::exists(file));
  std::filesystem::resize_file(file, std::filesystem::file_size(file) - 3);
  EXPECT_TRUE(!BakeCache::Load(handle, {}));
  std::filesystem::resize_file(file, 6);
  EXPECT_TRUE(!BakeCache::Load(handle, {}));
  std::filesystem::remove_all(folder.root.parent_path() / "cache");
}

// --- Vertices ---

WIESEL_TEST(PackedVertexKeepsItsValues) {
  Vertex3D vertex{};
  vertex.SetColor({0.2f, 0.5f, 1.0f});
  vertex.SetNormal(glm::normalize(glm::vec3(1.0f, -2.0f, 3.0f)));
  vertex.SetBone(2, 200, 0.25f);
  EXPECT_NEAR(glm::distance(vertex.Color(), glm::vec3(0.2f, 0.5f, 1.0f)), 0.0f,
              1e-3f);
  EXPECT_NEAR(glm::distance(vertex.Normal(), glm::normalize(glm::vec3(
                                                 1.0f, -2.0f, 3.0f))),
              0.0f, 1e-4f);
  EXPECT_TRUE(vertex.bone_indices[2] == 200);
  EXPECT_NEAR(vertex.bone_weights[2] / 65535.0f, 0.25f, 1e-4f);
  // How a mesh says that it has no tangents.
  EXPECT_TRUE(vertex.tangent == glm::i16vec4(0));
}

// --- Levels of detail ---

WIESEL_TEST(LodsGetCoarserAndSaySoHonestly) {
  for (bool faceted : {false, true}) {
    auto ball = MakeBall(40, faceted);
    BuildLods(*ball);
    EXPECT_TRUE(ball->lods.size() >= 3);
    uint32_t previous = static_cast<uint32_t>(ball->indices.size());
    float error = 0.0f;
    for (const MeshLod& lod : ball->lods) {
      EXPECT_TRUE(lod.index_count < previous);
      EXPECT_TRUE(lod.index_count % 3 == 0);
      EXPECT_TRUE(lod.error >= error);
      previous = lod.index_count;
      error = lod.error;
      // No triangle cuts deeper into the ball than the level admits.
      for (uint32_t i = 0; i < lod.index_count; i += 3) {
        glm::vec3 middle(0.0f);
        for (uint32_t corner = 0; corner < 3; corner++) {
          const Index index =
              ball->lod_indices[lod.first_index - ball->indices.size() + i +
                                corner];
          middle += glm::vec3(ball->vertices[index].ppos) / 3.0f;
        }
        EXPECT_TRUE(1.0f - glm::length(middle) < lod.error * 2.0f + 0.01f);
      }
    }
  }
}

WIESEL_TEST(SmallMeshHasNoLods) {
  auto ball = MakeBall(5, false);
  BuildLods(*ball);
  EXPECT_TRUE(ball->lods.empty());
  EXPECT_TRUE(ball->GetLod(0).index_count == ball->indices.size());
}

WIESEL_TEST(LodKeepsTheLineBetweenTwoColors) {
  const glm::vec3 red(1.0f, 0.0f, 0.0f);
  const glm::vec3 blue(0.0f, 0.0f, 1.0f);
  auto ball = MakeBall(40, true, [&](const glm::vec3& middle) {
    return middle.y > 0.0f ? red : blue;
  });
  BuildLods(*ball);
  EXPECT_TRUE(!ball->lods.empty());
  for (const MeshLod& lod : ball->lods) {
    for (uint32_t i = 0; i < lod.index_count; i += 3) {
      const Index* corner = ball->lod_indices.data() + lod.first_index -
                            ball->indices.size() + i;
      const Vertex3D& a = ball->vertices[corner[0]];
      const Vertex3D& b = ball->vertices[corner[1]];
      const Vertex3D& c = ball->vertices[corner[2]];
      EXPECT_TRUE(a.color == b.color && b.color == c.color);
      const float y = (a.ppos.y + b.ppos.y + c.ppos.y) / 3.0f;
      // A flat one on the line itself is on neither side.
      if (std::abs(y) > 0.01f) {
        EXPECT_TRUE(y > 0.0f ? a.Color().r > 0.9f : a.Color().b > 0.9f);
      }
    }
  }
}

WIESEL_TEST(OptimizedMeshHasTheSameTriangles) {
  auto ball = MakeBall(24, false);
  auto sum_of = [](const Mesh& mesh, const Index* indices, size_t count) {
    double area = 0.0;
    for (size_t i = 0; i < count; i += 3) {
      const glm::vec3 a = mesh.vertices[indices[i]].ppos;
      const glm::vec3 b = mesh.vertices[indices[i + 1]].ppos;
      const glm::vec3 c = mesh.vertices[indices[i + 2]].ppos;
      area += glm::length(glm::cross(b - a, c - a)) * 0.5;
    }
    return area;
  };
  BuildLods(*ball);
  const double full =
      sum_of(*ball, ball->indices.data(), ball->indices.size());
  const double lods =
      sum_of(*ball, ball->lod_indices.data(), ball->lod_indices.size());
  OptimizeMesh(*ball);
  EXPECT_NEAR(sum_of(*ball, ball->indices.data(), ball->indices.size()), full,
              1e-3);
  EXPECT_NEAR(
      sum_of(*ball, ball->lod_indices.data(), ball->lod_indices.size()), lods,
      1e-3);
}

WIESEL_TEST(ReducedModelStartsWithACoarserLevel) {
  auto ball = MakeBall(40, false);
  BuildLods(*ball);
  OptimizeMesh(*ball);
  const std::vector<MeshLod> lods = ball->lods;
  const size_t vertices = ball->vertices.size();
  const float size = glm::length(ball->bounds.Extents()) * 2.0f;
  EXPECT_TRUE(lods.size() >= 2);
  Model model;
  model.meshes = {ball};
  EXPECT_TRUE(!ReduceModel(model, 0.0f));
  EXPECT_TRUE(ball->lods.size() == lods.size());

  EXPECT_TRUE(ReduceModel(model, lods[0].error / size * 1.001f));
  EXPECT_TRUE(ball->indices.size() == lods[0].index_count);
  EXPECT_TRUE(ball->vertices.size() < vertices);
  EXPECT_TRUE(ball->lods.size() == lods.size() - 1);
  for (const Index index : ball->indices) {
    EXPECT_TRUE(index < ball->vertices.size());
  }
  for (size_t i = 0; i < ball->lods.size(); i++) {
    const MeshLod& lod = ball->lods[i];
    EXPECT_TRUE(lod.index_count == lods[i + 1].index_count);
    EXPECT_TRUE(lod.error == lods[i + 1].error);
    const size_t first = lod.first_index - ball->indices.size();
    EXPECT_TRUE(first + lod.index_count <= ball->lod_indices.size());
    for (size_t at = first; at < first + lod.index_count; at++) {
      const glm::vec3 position =
          ball->vertices[ball->lod_indices[at]].ppos;
      EXPECT_NEAR(glm::length(position), 1.0f, 0.001f);
    }
  }
}

WIESEL_TEST(LodFollowsTheSizeOnTheScreen) {
  auto ball = MakeBall(40, false);
  BuildLods(*ball);
  const auto coarsest = static_cast<uint32_t>(ball->lods.size());
  const glm::mat4 here(1.0f);
  auto level = [&](float distance, float pixels, const glm::mat4& model) {
    return SelectLod(*ball, ball->bounds, model, ViewFrom(distance, pixels));
  };
  EXPECT_TRUE(level(1.5f, 1.0f, here) == 0);
  EXPECT_TRUE(level(1e6f, 1.0f, here) == coarsest);
  EXPECT_TRUE(level(1e6f, 0.0f, here) == 0);
  uint32_t previous = 0;
  for (float distance = 2.0f; distance < 2000.0f; distance *= 1.5f) {
    const uint32_t now = level(distance, 1.0f, here);
    EXPECT_TRUE(now >= previous);
    // Accepting more never gives a finer one.
    EXPECT_TRUE(level(distance, 4.0f, here) >= now);
    // Something larger is seen better.
    EXPECT_TRUE(level(distance, 1.0f,
                      glm::scale(here, glm::vec3(1.0f, 3.0f, 1.0f))) <= now);
    previous = now;
  }
  EXPECT_TRUE(previous == coarsest);
}

// --- Models ---

WIESEL_TEST(BakedModelComesBackAsItWas) {
  Model model;
  model.file_textures = {{"skins/a.png", false, true}, {"texture_0", true}};
  auto ball = MakeBall(24, false);
  ball->mat->name = "skin";
  ball->node_index = 1;
  BuildLods(*ball);
  OptimizeMesh(*ball);
  model.meshes.push_back(ball);
  model.mesh_node_transforms = {glm::translate(glm::mat4(1.0f), {1, 2, 3})};
  model.bounds = ball->bounds;
  model.has_skeleton = true;
  model.has_animations = true;
  model.skeleton.bones = {{"hip", -1, glm::mat4(2.0f)}, {"arm", 0}};
  model.skeleton.bone_name_to_index = {{"hip", 0}, {"arm", 1}};
  NodeInfo root;
  root.name = "root";
  root.children = {1};
  NodeInfo arm;
  arm.name = "mixamorig:Arm";
  arm.parent_index = 0;
  arm.bone_index = 1;
  arm.mesh_indices = {0};
  arm.reference = NodeTransform{{1.0f, 0.0f, 0.0f}};
  model.node_hierarchy.nodes = {root, arm};
  model.node_hierarchy.node_name_to_index = {{"root", 0}, {arm.name, 1}};
  AnimationClip clip;
  clip.name = "wave";
  clip.duration = 12.0f;
  AnimationChannel channel;
  channel.node_name = arm.name;
  channel.rest = ChannelRest{{{0.0f, 5.0f, 0.0f}}};
  channel.rotation_keys = {{0.0f, glm::quat(1, 0, 0, 0)},
                           {3.0f, glm::quat(0, 1, 0, 0)}};
  clip.channels.push_back(channel);
  model.animation_clips.push_back(clip);
  Model::ImportedLight light;
  light.node_name = "lamp";
  light.type = Model::ImportedLight::Type::Spot;
  light.outer_cone_angle = 30.0f;
  model.imported_lights.push_back(light);

  std::vector<uint8_t> data = SerializeModel(model);
  EXPECT_TRUE(data == SerializeModel(model));
  std::shared_ptr<Model> back = ParseModel(data);
  EXPECT_TRUE(back != nullptr);
  EXPECT_TRUE(back->file_textures == model.file_textures);
  const Mesh& mesh = *back->meshes[0];
  EXPECT_TRUE(mesh.mat->name == "skin" && mesh.node_index == 1);
  EXPECT_TRUE(mesh.vertices.size() == ball->vertices.size());
  EXPECT_TRUE(std::memcmp(mesh.vertices.data(), ball->vertices.data(),
                          mesh.vertices.size() * sizeof(Vertex3D)) == 0);
  EXPECT_TRUE(mesh.indices.size() == ball->indices.size());
  EXPECT_TRUE(mesh.lods.size() == ball->lods.size());
  EXPECT_TRUE(mesh.lod_indices.size() == ball->lod_indices.size());
  EXPECT_TRUE(mesh.bounds.max == ball->bounds.max);
  EXPECT_TRUE(back->mesh_node_transforms == model.mesh_node_transforms);
  EXPECT_TRUE(back->has_skeleton && back->has_animations);
  EXPECT_TRUE(back->skeleton.FindBone("arm") == 1);
  EXPECT_TRUE(back->node_hierarchy.FindNode("arm") == 1);
  EXPECT_TRUE(back->node_hierarchy.nodes[1].reference->position.x == 1.0f);
  EXPECT_TRUE(!back->node_hierarchy.nodes[0].reference);
  const AnimationChannel& played = back->animation_clips[0].channels[0];
  EXPECT_TRUE(played.rest->local.position.y == 5.0f);
  EXPECT_TRUE(played.rotation_keys.size() == 2 &&
              played.rotation_keys[1].value.x == 1.0f);
  EXPECT_TRUE(back->imported_lights[0].type ==
              Model::ImportedLight::Type::Spot);

  for (size_t size : {size_t{0}, data.size() / 2, data.size() - 1}) {
    std::vector<uint8_t> cut(data.begin(),
                             data.begin() + static_cast<ptrdiff_t>(size));
    EXPECT_TRUE(ParseModel(cut) == nullptr);
  }
}
