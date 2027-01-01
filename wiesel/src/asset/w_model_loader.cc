
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "asset/w_model_loader.h"

#include <assimp/IOStream.hpp>
#include <assimp/IOSystem.hpp>
#include <chrono>
#include <functional>
#include <future>
#include <set>

#include "animation/w_animation_clip_asset.h"
#include "animation/w_pose.h"
#include "asset/w_asset_links.h"
#include "asset/w_asset_manager.h"
#include "asset/w_asset_properties.h"
#include "asset/w_asset_registry.h"
#include "asset/w_asset_upload.h"
#include "asset/w_bake_cache.h"
#include "asset/w_model_bake.h"
#include "game/w_game_loader.h"
#include "rendering/w_mesh.h"
#include "rendering/w_renderer.h"
#include "rendering/w_texture_image.h"
#include "w_engine.h"

namespace wiesel {

// ---- VFS-backed Assimp IO ----

class VfsAssimpIOStream : public Assimp::IOStream {
  friend class VfsAssimpIOSystem;

 public:
  explicit VfsAssimpIOStream(VfsFile file) : file_(std::move(file)) {}

  ~VfsAssimpIOStream() override = default;

  size_t Read(void* pvBuffer, size_t pSize, size_t pCount) override {
    size_t bytes_requested = pSize * pCount;
    size_t bytes_read = file_.Read(pvBuffer, bytes_requested);
    return bytes_read / pSize;
  }

  size_t Write(const void* /*pvBuffer*/, size_t /*pSize*/,
               size_t /*pCount*/) override {
    return 0;  // Read-only
  }

  aiReturn Seek(size_t pOffset, aiOrigin pOrigin) override {
    switch (pOrigin) {
      case aiOrigin_SET:
        file_.Seek(pOffset);
        break;
      case aiOrigin_CUR:
        file_.SeekRelative(static_cast<int64_t>(pOffset));
        break;
      case aiOrigin_END:
        file_.Seek(file_.Size() - pOffset);
        break;
      default:
        return aiReturn_FAILURE;
    }
    return aiReturn_SUCCESS;
  }

  size_t Tell() const override { return file_.Tell(); }

  size_t FileSize() const override { return file_.Size(); }

  void Flush() override {}

 private:
  VfsFile file_;
};

class VfsAssimpIOSystem : public Assimp::IOSystem {
 public:
  VfsAssimpIOSystem(std::shared_ptr<VirtualFileSystem> vfs,
                    const std::string& base_dir)
      : vfs_(std::move(vfs)), base_dir_(base_dir) {}

  ~VfsAssimpIOSystem() override = default;

  bool Exists(const char* pFile) const override {
    return vfs_->FileExists(ResolvePath(pFile));
  }

  char getOsSeparator() const override { return '/'; }

  Assimp::IOStream* Open(const char* pFile, const char* /*pMode*/) override {
    std::string resolved = ResolvePath(pFile);
    if (!vfs_->FileExists(resolved)) {
      return nullptr;
    }
    opened_.insert(resolved);
    VfsFile file = vfs_->Open(resolved);
    return new VfsAssimpIOStream(std::move(file));
  }

  // Every file that was read: the model and what it keeps beside itself.
  const std::set<std::string>& Opened() const { return opened_; }

  void Close(Assimp::IOStream* pFile) override { delete pFile; }

 private:
  std::string ResolvePath(const char* pFile) const {
    std::string path(pFile);
    // If already a VFS path (has :// scheme), use as-is
    if (path.find("://") != std::string::npos) {
      return path;
    }
    // If absolute path starting with /, use as-is
    if (!path.empty() && path[0] == '/') {
      return path;
    }
    // Relative path: resolve against the model's base directory
    return base_dir_ + "/" + path;
  }

  std::shared_ptr<VirtualFileSystem> vfs_;
  std::string base_dir_;
  std::set<std::string> opened_;
};

// Populated by PreDecodeTextures before calling LoadSync on child textures,
// so the texture loader grabs pre-decoded pixels without re-importing Assimp.
static thread_local std::unordered_map<std::string,
                                       std::shared_ptr<DecodedTextureData>>
    tl_decoded_texture_cache;

static DecodedTextureData DecodeTexture(const aiTexture& texture) {
  DecodedTextureData out;
  if (texture.mHeight == 0) {
    // A picture file inside the model, mWidth bytes of it.
    out.pixels = stbi_load_from_memory(
        reinterpret_cast<const stbi_uc*>(texture.pcData),
        static_cast<int>(texture.mWidth), &out.width, &out.height,
        &out.channels, STBI_rgb_alpha);
  } else {
    out.width = static_cast<int>(texture.mWidth);
    out.height = static_cast<int>(texture.mHeight);
    out.channels = STBI_rgb_alpha;
    const size_t count = static_cast<size_t>(out.width) * out.height;
    out.pixels = static_cast<stbi_uc*>(std::malloc(count * STBI_rgb_alpha));
    for (size_t i = 0; out.pixels && i < count; i++) {
      const aiTexel& texel = texture.pcData[i];
      out.pixels[i * 4 + 0] = texel.r;
      out.pixels[i * 4 + 1] = texel.g;
      out.pixels[i * 4 + 2] = texel.b;
      out.pixels[i * 4 + 3] = texel.a;
    }
  }
  if (out.pixels) {
    out.has_semi_transparency = HasSemiTransparency(
        out.pixels, static_cast<size_t>(out.width) * out.height);
  }
  return out;
}

static glm::mat4 ConvertMatrix(const aiMatrix4x4& from) {
  return glm::transpose(glm::make_mat4(&from.a1));
}

// The textures of a material that ProcessMesh reads.
static constexpr aiTextureType kLinkedTextureTypes[] = {
    aiTextureType_DIFFUSE,    aiTextureType_NORMALS,
    aiTextureType_SPECULAR,   aiTextureType_BASE_COLOR,
    aiTextureType_DIFFUSE_ROUGHNESS, aiTextureType_METALNESS,
    aiTextureType_OPACITY,
};

// A texture as the model file names it, seen from the folder of the model. An
// absolute path is one on the author's machine, so only its file name counts.
static std::string RelativeTextureName(const std::string& raw) {
  size_t last_sep = raw.find_last_of("/\\");
  if (last_sep != std::string::npos &&
      (raw.find(':') != std::string::npos || raw[0] == '/')) {
    return raw.substr(last_sep + 1);
  }
  return raw;
}

static void PreDecodeTextures(Model& model, const aiScene& scene);
static AssetHandle LoadModelTexture(const Model& model, AssetLinks& links,
                                    const ModelTexture& texture);
static bool LoadTexture(Model& model, AssetLinks& links,
                        std::shared_ptr<Mesh> mesh, aiMaterial* mat,
                        aiTextureType type, const aiScene& scene);
static std::shared_ptr<Mesh> ProcessMesh(Model& model, AssetLinks& links,
                                         aiMesh* aiMesh,
                                         const aiScene& aiScene);
static void ProcessNode(Model& model, AssetLinks& links, aiNode* node,
                        const aiScene& scene,
                        std::vector<std::shared_ptr<Mesh>>& meshes,
                        std::unordered_map<aiMesh*, int32_t>& mesh_cache,
                        int32_t parent_node_index);
static void LinkBones(Model& model);
static void ExtractAnimations(Model& model, const aiScene& scene);

std::unique_ptr<aiScene> LoadAssimpScene(const std::string& path,
                                         bool convert_to_left_handed,
                                         std::vector<std::string>* files) {
  LOG_INFO("Loading model: {}", path);

  std::string base_dir = path;
  size_t last_slash = base_dir.rfind('/');
  if (last_slash != std::string::npos) {
    base_dir = base_dir.substr(0, last_slash);
  }

  Assimp::Importer importer;
  auto* io = new VfsAssimpIOSystem(Engine::vfs(), base_dir);
  importer.SetIOHandler(io);  // which owns it from here on
  importer.SetPropertyInteger(AI_CONFIG_PP_SBP_REMOVE,
                              aiPrimitiveType_LINE | aiPrimitiveType_POINT);
  // Normalize FBX scale (Blender exports in cm, we use meters)
  importer.SetPropertyFloat(AI_CONFIG_GLOBAL_SCALE_FACTOR_KEY, 1.0f);
  uint32_t flags = aiProcess_Triangulate | aiProcess_CalcTangentSpace |
                   aiProcess_FlipUVs | aiProcess_JoinIdenticalVertices |
                   aiProcess_LimitBoneWeights | aiProcess_GlobalScale |
                   aiProcessPreset_TargetRealtime_Fast;
  if (convert_to_left_handed) {
    flags |= aiProcess_ConvertToLeftHanded;
  }
  importer.ReadFile(path.c_str(), flags);
  if (files) {
    files->assign(io->Opened().begin(), io->Opened().end());
  }
  aiScene* scene = importer.GetOrphanedScene();

  if (!scene || (scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE) ||
      !scene->mRootNode) {
    DCON_LOG_ERROR("Failed to load model {}: {} (scene={}, flags={}, root={})",
                   path, importer.GetErrorString(), (void*)scene,
                   scene ? scene->mFlags : 0,
              scene ? (void*)scene->mRootNode : nullptr);
    return nullptr;
  }

  return std::unique_ptr<aiScene>(scene);
}

DecodedTextureData DecodeEmbeddedTexture(const std::string& path) {
  // Loading the model has just decoded its textures.
  auto cached = tl_decoded_texture_cache.find(path);
  if (cached != tl_decoded_texture_cache.end()) {
    std::shared_ptr<DecodedTextureData> decoded = std::move(cached->second);
    tl_decoded_texture_cache.erase(cached);
    if (decoded && decoded->pixels) {
      return std::move(*decoded);
    }
  }

  // The texture alone is loaded again.
  const size_t hash = path.find('#');
  const std::string model_path = path.substr(0, hash);
  const std::string fragment = path.substr(hash + 1);
  constexpr std::string_view kPrefix = "texture_";
  if (!fragment.starts_with(kPrefix)) {
    DCON_LOG_ERROR("Not a texture inside a model: {}", path);
    return {};
  }
  const int index = std::atoi(fragment.c_str() + kPrefix.size());
  Assimp::Importer importer;
  importer.SetIOHandler(new VfsAssimpIOSystem(
      Engine::vfs(), VirtualFileSystem::Parent(model_path)));
  importer.ReadFile(model_path.c_str(), aiProcess_Triangulate);
  const aiScene* scene = importer.GetScene();
  if (!scene || index < 0 || index >= static_cast<int>(scene->mNumTextures)) {
    DCON_LOG_ERROR("There is no texture {} in {}", index, model_path);
    return {};
  }
  return DecodeTexture(*scene->mTextures[index]);
}

// Where the files made from a model go, without what tells them apart.
static std::string ExtractedPathBase(const Model& model) {
  return VirtualFileSystem::Parent(model.model_path) + "/" +
         VirtualFileSystem::Stem(model.model_path) + "_";
}

// The asset a model calls `name`. The first time it is the file at `vfs_path`,
// which `create` writes unless it is there. Invalid in an archive that was
// exported without the link.
static AssetHandle LinkExtracted(
    const Model& model, AssetLinks& links, AssetLinks::Kind kind,
    const std::string& name, AssetType type, const std::string& vfs_path,
    const std::function<AssetHandle()>& create) {
  AssetHandle handle = links.Find(kind, name);
  if (Engine::asset_manager().HasAsset(handle)) {
    return handle;
  }
  if (!links.IsWritable()) {
    LOG_ERROR("{} has no {} linked as '{}'", model.model_path,
              AssetTypeToString(type), name);
    return {};
  }
  handle = Engine::vfs()->FileExists(vfs_path)
               ? GameLoader::ImportAsset(VirtualFileSystem::Stem(vfs_path),
                                         type, vfs_path)
               : create();
  links.Set(kind, name, handle);
  return handle;
}

static std::string MaterialName(const std::string& name, size_t mesh_index) {
  return name.empty() ? "Material_" + std::to_string(mesh_index) : name;
}

// Gives each mesh the material asset that stands for its material, which is
// where edits are kept.
static void LinkMaterials(Model& model, AssetLinks& links) {
  std::unordered_map<AssetHandle, std::shared_ptr<Material>> loaded;
  for (size_t i = 0; i < model.meshes.size(); i++) {
    Mesh& mesh = *model.meshes[i];
    if (!mesh.mat) {
      continue;
    }
    std::string name = MaterialName(mesh.mat->name, i);
    std::string vfs_path = ExtractedPathBase(model) + name + ".wmat";
    bool created = false;
    AssetHandle handle = LinkExtracted(
        model, links, AssetLinks::Kind::kMaterial, name, AssetType::Material,
        vfs_path, [&]() {
          created = true;
          return AssetRegistry::Create<Material>(name, AssetType::Material,
                                                 vfs_path, mesh.mat);
        });
    if (!handle.IsValid()) {
      continue;
    }
    mesh.material_handle = handle;
    if (created) {
      mesh.mat->asset_handle = handle;
      loaded[handle] = mesh.mat;
      continue;
    }
    std::shared_ptr<Material>& material = loaded[handle];
    if (!material) {
      AssetRegistry::LoadJson(handle);
      material = Engine::asset_manager().Get<Material>(handle);
    }
    if (material) {
      mesh.mat = material;
    }
  }
}

static std::string ClipName(const std::string& name, size_t index) {
  return name.empty() ? "Clip_" + std::to_string(index) : name;
}

// Writes each clip of the model that is not a file of its own yet to one.
static void LinkClips(const Model& model, AssetLinks& links) {
  for (size_t i = 0; i < model.animation_clips.size(); i++) {
    const AnimationClip& clip = model.animation_clips[i];
    std::string name = ClipName(clip.name, i);
    std::string vfs_path = ExtractedPathBase(model) + name + ".wanimclip";
    LinkExtracted(model, links, AssetLinks::Kind::kClip, name,
                  AssetType::AnimClip, vfs_path, [&]() {
                    auto data = std::make_shared<AnimClipAssetData>();
                    data->duration = clip.duration;
                    data->ticks_per_second = clip.ticks_per_second;
                    data->loop = true;
                    data->bone_channels = clip.channels;
                    RememberRest(data->bone_channels, model.node_hierarchy);
                    LOG_INFO("Extracting animation clip: {}", vfs_path);
                    return AssetRegistry::Create<AnimClipAssetData>(
                        name, AssetType::AnimClip, vfs_path, data);
                  });
  }
}

bool AreModelLinksComplete(AssetHandle handle) {
  const AssetMetadata* meta = Engine::asset_manager().GetMetadata(handle);
  if (!meta) {
    return false;
  }
  const std::string& path = meta->virtual_source_path;
  AssetLinks links = AssetLinks::Read(path);

  Assimp::Importer importer;
  importer.SetIOHandler(new VfsAssimpIOSystem(
      Engine::vfs(), VirtualFileSystem::Parent(path)));
  const aiScene* scene = importer.ReadFile(path.c_str(), 0);
  if (!scene) {
    return false;
  }

  // Only what a mesh uses gets linked, a file can hold more.
  std::set<uint32_t> used_materials;
  for (uint32_t m = 0; m < scene->mNumMeshes; m++) {
    used_materials.insert(scene->mMeshes[m]->mMaterialIndex);
  }
  for (uint32_t index : used_materials) {
    const aiMaterial& material = *scene->mMaterials[index];
    // A material without a name is linked by the place of its mesh, which is
    // only known once the model is loaded.
    std::string name = material.GetName().C_Str();
    if (name.empty() ? !links.HasAny(AssetLinks::Kind::kMaterial)
                     : !links.Find(AssetLinks::Kind::kMaterial, name)) {
      return false;
    }
    for (aiTextureType type : kLinkedTextureTypes) {
      aiString texture;
      if (material.GetTexture(type, 0, &texture) != AI_SUCCESS ||
          texture.length == 0) {
        continue;
      }
      std::string texture_name = texture.C_Str();
      bool embedded = texture_name[0] == '*';
      if (!(embedded ? links.Find(AssetLinks::Kind::kEmbedded,
                                  "texture_" + texture_name.substr(1))
                     : links.Find(AssetLinks::Kind::kTexture,
                                  RelativeTextureName(texture_name)))) {
        return false;
      }
    }
  }
  for (uint32_t a = 0; a < scene->mNumAnimations; a++) {
    if (!links.Find(AssetLinks::Kind::kClip,
                    ClipName(scene->mAnimations[a]->mName.C_Str(), a))) {
      return false;
    }
  }
  return true;
}

// The cameras and lights in the file of a model.
static void ImportCamerasAndLights(Model& model, const aiScene& scene) {
  // FBX files store properties in scene units (often centimeters).
  // aiProcess_GlobalScale scales geometry but not camera/light values,
  // so we read the unit scale factor and apply it manually.
  float unit_scale = 0.01f;  // default: assume FBX cm -> meters
  if (scene.mMetaData) {
    // UnitScaleFactor tells us how many cm one FBX unit is.
    // e.g. 1.0 means 1 unit = 1 cm, 2.54 means 1 unit = 1 inch
    float float_val = 0.0f;
    double double_val = 0.0;
    if (scene.mMetaData->Get("UnitScaleFactor", double_val) &&
        double_val > 0.0) {
      unit_scale = static_cast<float>(double_val) * 0.01f;
    } else if (scene.mMetaData->Get("UnitScaleFactor", float_val) &&
               float_val > 0.0f) {
      unit_scale = float_val * 0.01f;
    }
  }

  // Extract cameras from the scene
  for (unsigned int i = 0; i < scene.mNumCameras; i++) {
    const aiCamera* cam = scene.mCameras[i];
    Model::ImportedCamera ic;
    ic.node_name = cam->mName.C_Str();
    ic.fov = glm::degrees(cam->mHorizontalFOV * 2.0f);
    ic.near_plane = cam->mClipPlaneNear * unit_scale;
    ic.far_plane = cam->mClipPlaneFar * unit_scale;
    ic.aspect_ratio = cam->mAspect;
    ic.look_at = {cam->mLookAt.x, cam->mLookAt.y, cam->mLookAt.z};
    ic.up = {cam->mUp.x, cam->mUp.y, cam->mUp.z};
    model.imported_cameras.push_back(ic);
  }

  // Extract lights from the scene
  for (unsigned int i = 0; i < scene.mNumLights; i++) {
    const aiLight* light = scene.mLights[i];
    Model::ImportedLight il;
    il.node_name = light->mName.C_Str();

    // FBX light colors can be unnormalized (e.g. 1000).
    // Normalize color to 0-1 and store intensity separately.
    glm::vec3 raw_color = {light->mColorDiffuse.r, light->mColorDiffuse.g,
                           light->mColorDiffuse.b};
    float max_channel =
        glm::max(raw_color.r, glm::max(raw_color.g, raw_color.b));
    if (max_channel > 0.0f) {
      il.color = raw_color / max_channel;
    } else {
      il.color = {1.0f, 1.0f, 1.0f};
    }
    // Store raw intensity but the engine's density is typically 0-10 range,
    // so we don't pass the raw FBX value directly
    il.intensity = glm::clamp(max_channel, 0.0f, 10.0f);

    il.attenuation_constant = light->mAttenuationConstant;
    il.attenuation_linear = light->mAttenuationLinear;
    il.attenuation_quadratic = light->mAttenuationQuadratic;
    // FBX often stores no meaningful attenuation. Use sensible defaults
    // when both falloff terms are effectively zero.
    if (il.attenuation_linear < 1e-6f && il.attenuation_quadratic < 1e-6f) {
      il.attenuation_constant = 1.0f;
      il.attenuation_linear = 0.09f;
      il.attenuation_quadratic = 0.032f;
    }

    switch (light->mType) {
      case aiLightSource_DIRECTIONAL:
        il.type = Model::ImportedLight::Type::Directional;
        break;
      case aiLightSource_POINT:
        il.type = Model::ImportedLight::Type::Point;
        break;
      case aiLightSource_SPOT:
        il.type = Model::ImportedLight::Type::Spot;
        il.inner_cone_angle = glm::degrees(light->mAngleInnerCone);
        il.outer_cone_angle = glm::degrees(light->mAngleOuterCone);
        break;
      default:
        il.type = Model::ImportedLight::Type::Point;
        break;
    }
    model.imported_lights.push_back(il);
  }
}

// Reads a model from its file, with the textures it uses. `files` are all the
// files that took.
static std::shared_ptr<Model> ImportModel(const std::string& path,
                                          AssetLinks& links,
                                          const AssetMetadata& meta,
                                          std::vector<std::string>& files) {
  PROFILE_ZONE_SCOPED();
  std::unique_ptr<aiScene> scene = LoadAssimpScene(path, true, &files);
  if (!scene) {
    return nullptr;
  }
  meta.load_progress.store(0.2f);

  auto model = std::make_shared<Model>();
  model->model_path = path;
  model->textures_path = VirtualFileSystem::Parent(path);

  // Decodes all embedded textures in parallel. Results go into
  // tl_decoded_texture_cache, where DecodeEmbeddedTexture takes them.
  PreDecodeTextures(*model, *scene);
  meta.load_progress.store(0.5f);

  // Cache of aiMesh* -> mesh_index so identical submeshes referenced by
  // multiple nodes share one wiesel::Mesh (and thus one vertex/index buffer).
  // This is what lets the GPU instancer batch them at render time.
  std::unordered_map<aiMesh*, int32_t> mesh_cache;
  ProcessNode(*model, links, scene->mRootNode, *scene, model->meshes,
              mesh_cache, -1);
  tl_decoded_texture_cache.clear();

  model->ComputeMeshNodeTransforms();
  model->ComputeBounds();
  ImportCamerasAndLights(*model, *scene);
  model->node_hierarchy.IndexPlainNames();
  LinkBones(*model);
  ExtractAnimations(*model, *scene);
  if (model->has_animations) {
    UseBindPoseAsReference(*model);
  }
  return model;
}

// Whether every material and clip of a model has an asset. If not, only the
// model file can tell what to make of it.
static bool HasAllLinks(const Model& model, const AssetLinks& links) {
  const AssetManager& manager = Engine::asset_manager();
  for (const ModelTexture& texture : model.file_textures) {
    // One that is not there has nothing to link. It was reported before.
    if (texture.embedded &&
        !links.Find(AssetLinks::Kind::kEmbedded, texture.name).IsValid()) {
      return false;
    }
  }
  for (size_t i = 0; i < model.meshes.size(); i++) {
    if (!manager.HasAsset(links.Find(
            AssetLinks::Kind::kMaterial,
            MaterialName(model.meshes[i]->mat->name, i)))) {
      return false;
    }
  }
  for (size_t i = 0; i < model.animation_clips.size(); i++) {
    if (!manager.HasAsset(
            links.Find(AssetLinks::Kind::kClip,
                       ClipName(model.animation_clips[i].name, i)))) {
      return false;
    }
  }
  return true;
}

// The model as it was stored in the bake cache, with its textures. Null when
// it has to be imported.
static std::shared_ptr<Model> LoadBakedModel(const AssetHandle& handle,
                                             const BakeKey& key,
                                             const std::string& path,
                                             AssetLinks& links) {
  std::optional<std::vector<uint8_t>> data = BakeCache::Load(handle, key);
  std::shared_ptr<Model> model = data ? ParseModel(*data) : nullptr;
  // An archive cannot get new links, and what it lacks is reported later on.
  if (!model || (links.IsWritable() && !HasAllLinks(*model, links))) {
    return nullptr;
  }
  model->model_path = path;
  model->textures_path = VirtualFileSystem::Parent(path);
  for (const std::shared_ptr<Mesh>& mesh : model->meshes) {
    mesh->model_path = path;
  }
  for (const ModelTexture& texture : model->file_textures) {
    LoadModelTexture(*model, links, texture);
  }
  return model;
}

std::optional<BakeKey> ModelBakeKey(const AssetMetadata& meta) {
  const auto* own = meta.GetProperties<ModelAssetProperties>();
  const ModelAssetProperties properties = own ? *own : ModelAssetProperties{};
  if (!properties.bake) {
    return std::nullopt;
  }
  return BakeKey{kModelBakeVersion,
                 HashBytes(&properties.lods, sizeof(properties.lods))};
}

bool IsModelBaked(const AssetHandle& handle) {
  const AssetMetadata* meta = Engine::asset_manager().GetMetadata(handle);
  const std::optional<BakeKey> key =
      meta ? ModelBakeKey(*meta) : std::nullopt;
  if (!key) {
    return false;
  }
  const std::optional<std::vector<uint8_t>> data =
      BakeCache::Load(handle, *key);
  const std::shared_ptr<Model> model = data ? ParseModel(*data) : nullptr;
  return model &&
         HasAllLinks(*model, AssetLinks::Read(meta->virtual_source_path));
}

bool LoadModelAsset(AssetHandle handle) {
  PROFILE_ZONE_SCOPED();
  AssetManager& asset_manager = Engine::asset_manager();
  const AssetMetadata* meta = asset_manager.GetMetadata(handle);
  if (!meta) {
    DCON_LOG_ERROR("LoadModel: invalid handle");
    return false;
  }
  using Clock = std::chrono::steady_clock;
  const Clock::time_point start = Clock::now();
  const std::string path = meta->virtual_source_path;
  const std::optional<BakeKey> key = ModelBakeKey(*meta);
  AssetLinks links = AssetLinks::Read(path);

  // Textures, vertex and index buffers all go up in one submission.
  ScopedAssetUpload upload;
  std::shared_ptr<Model> model;
  if (key) {
    model = LoadBakedModel(handle, *key, path, links);
  }
  const bool was_baked = model != nullptr;
  if (!model) {
    std::vector<std::string> files;
    model = ImportModel(path, links, *meta, files);
    if (!model) {
      asset_manager.SetLoadState(handle, AssetLoadState::Loading,
                                 AssetLoadState::Failed);
      return false;
    }
    const auto* properties = meta->GetProperties<ModelAssetProperties>();
    for (const std::shared_ptr<Mesh>& mesh : model->meshes) {
      if (!properties || properties->lods) {
        BuildLods(*mesh);
      }
      OptimizeMesh(*mesh);
    }
    if (key) {
      BakeCache::Store(handle, *key, files, SerializeModel(*model));
    }
  }
  meta->load_progress.store(0.8f);

  uint64_t vertices = 0;
  for (const std::shared_ptr<Mesh>& mesh : model->meshes) {
    mesh->Allocate();
    vertices += mesh->vertices.size();
  }
  upload.Submit();
  model->bone_reach = model->FindBoneReach();
  // Only what LoadModelGeometry can read again.
  if (key && BakeCache::FreshSources(handle, *key)) {
    for (const std::shared_ptr<Mesh>& mesh : model->meshes) {
      mesh->ReleaseGeometry();
    }
  }
  meta->load_progress.store(0.95f);
  LOG_INFO(
      "{} {} in {:.0f} ms: {} meshes, {} vertices, {} bones, {} clips",
      was_baked ? "Loaded" : "Imported", path,
      std::chrono::duration<double, std::milli>(Clock::now() - start).count(),
      model->meshes.size(), vertices, model->skeleton.bones.size(),
      model->animation_clips.size());

  // Creating assets tells the editor about them, so on the main thread.
  Engine::app().SubmitToMainThread([model, handle, links]() mutable {
    AssetManager& mgr = Engine::asset_manager();
    LinkMaterials(*model, links);
    LinkClips(*model, links);
    links.Save(model->model_path, handle);

    mgr.SetLoadState(handle, AssetLoadState::Loading, AssetLoadState::Loaded);
    mgr.Store(handle, model);
  });
  return true;
}

std::shared_ptr<const Model> LoadModelGeometry(const AssetHandle& handle) {
  AssetManager& manager = Engine::asset_manager();
  std::shared_ptr<Model> loaded = manager.Get<Model>(handle);
  if (!loaded) {
    manager.LoadSync(handle);
    loaded = manager.Get<Model>(handle);
  }
  if (!loaded || std::ranges::all_of(loaded->meshes, [](const auto& mesh) {
        return mesh->VertexCount() == mesh->vertices.size();
      })) {
    return loaded;
  }
  const AssetMetadata* meta = manager.GetMetadata(handle);
  const std::optional<BakeKey> key =
      meta ? ModelBakeKey(*meta) : std::nullopt;
  const std::optional<std::vector<uint8_t>> data =
      key ? BakeCache::Load(handle, *key) : std::nullopt;
  std::shared_ptr<Model> model = data ? ParseModel(*data) : nullptr;
  if (!model) {
    LOG_ERROR("The geometry of {} cannot be read again", loaded->model_path);
  }
  return model;
}

static void PreDecodeTextures(Model& model, const aiScene& scene) {
  struct EmbeddedTask {
    int index;
    std::string key;
    aiTexture* tex;
  };

  std::set<int> seen_indices;
  std::vector<EmbeddedTask> embedded_tasks;
  for (unsigned int m = 0; m < scene.mNumMaterials; m++) {
    aiMaterial* mat = scene.mMaterials[m];
    for (aiTextureType tex_type : kLinkedTextureTypes) {
      for (unsigned int i = 0; i < mat->GetTextureCount(tex_type); i++) {
        aiString str;
        mat->GetTexture(tex_type, i, &str);
        std::string s = str.C_Str();
        if (s.empty() || s[0] != '*') {
          continue;
        }
        int idx = std::atoi(s.c_str() + 1);
        if (idx < 0 || static_cast<unsigned>(idx) >= scene.mNumTextures) {
          continue;
        }
        if (seen_indices.contains(idx)) {
          continue;
        }
        seen_indices.insert(idx);
        std::string key = model.model_path + "#texture_" + std::to_string(idx);
        embedded_tasks.push_back({idx, key, scene.mTextures[idx]});
      }
    }
  }

  if (embedded_tasks.empty()) {
    return;
  }

  std::vector<
      std::future<std::pair<std::string, std::shared_ptr<DecodedTextureData>>>>
      futures;
  for (auto& task : embedded_tasks) {
    futures.push_back(std::async(
        std::launch::async,
        [task]()
            -> std::pair<std::string, std::shared_ptr<DecodedTextureData>> {
          return {task.key, std::make_shared<DecodedTextureData>(
                                DecodeTexture(*task.tex))};
        }));
  }

  for (auto& f : futures) {
    auto [key, data] = f.get();
    if (data) {
      tl_decoded_texture_cache[key] = std::move(data);
    }
  }
}

// The handle of the texture a model calls `name`. The first time it comes from
// the file next to the model, or a new one is given to a texture inside it.
// `is_new` tells whether nobody could have set it up in the inspector yet.
static AssetHandle LinkTexture(const Model& model, AssetLinks& links,
                               AssetLinks::Kind kind, const std::string& name,
                               bool& is_new) {
  AssetManager& asset_manager = Engine::asset_manager();
  AssetHandle handle = links.Find(kind, name);
  is_new = false;
  if (asset_manager.HasAsset(handle)) {
    return handle;
  }

  if (kind == AssetLinks::Kind::kEmbedded) {
    if (!handle.IsValid()) {
      handle = AssetHandle::Generate();
      links.Set(kind, name, handle);
    }
    asset_manager.Register(handle, name, AssetType::Texture,
                           model.model_path + "#" + name);
    is_new = true;
    return handle;
  }

  if (!links.IsWritable()) {
    LOG_ERROR("{} has no texture linked as '{}'", model.model_path, name);
    return {};
  }
  std::string vfs_path =
      VirtualFileSystem::ResolveRelative(model.textures_path, name);
  if (vfs_path.empty() || !Engine::vfs()->FileExists(vfs_path)) {
    LOG_WARN("{} uses the texture '{}', which is not there", model.model_path,
             name);
    return {};
  }
  handle = asset_manager.FindBySourcePath(vfs_path);
  if (!handle.IsValid()) {
    handle = GameLoader::ImportAsset(VirtualFileSystem::Stem(vfs_path),
                                     AssetType::Texture, vfs_path);
    is_new = true;
  }
  links.Set(kind, name, handle);
  return handle;
}

// Links a texture of a model and loads it.
static AssetHandle LoadModelTexture(const Model& model, AssetLinks& links,
                                    const ModelTexture& texture) {
  AssetManager& asset_manager = Engine::asset_manager();
  const AssetLinks::Kind kind = texture.embedded ? AssetLinks::Kind::kEmbedded
                                                 : AssetLinks::Kind::kTexture;
  bool is_new = false;
  AssetHandle handle = LinkTexture(model, links, kind, texture.name, is_new);
  if (!handle.IsValid()) {
    return handle;
  }
  // The model knows what the texture is for, so it beats the guess from the
  // file name. But only on first import, or importing the model again would
  // discard whatever the user set in the inspector.
  if (is_new) {
    auto* meta =
        const_cast<AssetMetadata*>(asset_manager.GetMetadata(handle));
    if (meta) {
      auto& props = meta->GetOrCreateProperties<TextureAssetProperties>();
      props.asset_type = texture.is_color ? TextureAssetType::Default
                                          : TextureAssetType::NormalMap;
      props.color_space = texture.is_color ? TextureColorSpace::Srgb
                                           : TextureColorSpace::Linear;
    }
  }
  if (asset_manager.GetLoadState(handle) != AssetLoadState::Loaded) {
    asset_manager.LoadSync(handle);
  }
  return handle;
}

static bool LoadTexture(Model& model, AssetLinks& links,
                        std::shared_ptr<Mesh> mesh, aiMaterial* mat,
                        aiTextureType type, const aiScene& scene) {
  size_t count = mat->GetTextureCount(type);
  if (count > 1) {
    LOG_WARN("Mesh has more than one texture for type {}",
             std::to_string(type));
  }

  TextureType tex_type = static_cast<TextureType>(type);

  for (unsigned int i = 0; i < count; i++) {
    aiString str;
    mat->GetTexture(type, i, &str);
    std::string s = std::string(str.C_Str());
    if (s.empty()) {
      continue;
    }

    ModelTexture texture;
    texture.is_color =
        tex_type == TextureTypeDiffuse || tex_type == TextureTypeBaseColor;
    if (s[0] == '*') {
      int tex_index = std::atoi(s.c_str() + 1);
      if (tex_index < 0 || tex_index >= static_cast<int>(scene.mNumTextures)) {
        continue;
      }
      texture.embedded = true;
      texture.name = "texture_" + std::to_string(tex_index);
    } else {
      texture.name = RelativeTextureName(s);
    }
    if (std::ranges::find(model.file_textures, texture) ==
        model.file_textures.end()) {
      model.file_textures.push_back(texture);
    }

    AssetHandle tex_handle = LoadModelTexture(model, links, texture);
    if (!tex_handle.IsValid()) {
      continue;
    }
    Material::Set(mesh->mat, tex_handle, tex_type);
    return true;
  }
  return false;
}

static std::shared_ptr<Mesh> ProcessMesh(Model& model, AssetLinks& links,
                                         aiMesh* aiMesh,
                                         const aiScene& aiScene) {
  std::vector<Vertex3D> vertices;
  std::vector<Index> indices;

  aiMaterial* material = aiScene.mMaterials[aiMesh->mMaterialIndex];

  std::shared_ptr<Mesh> mesh = std::make_shared<Mesh>();

  aiString ai_mat_name;
  if (material->Get(AI_MATKEY_NAME, ai_mat_name) == AI_SUCCESS) {
    mesh->mat->name = ai_mat_name.C_Str();
  }

  uint32_t flags = 0;
  flags |= MaterialFlagHasTexture *
           LoadTexture(model, links, mesh, material, aiTextureType_DIFFUSE, aiScene);
  flags |= MaterialFlagHasNormalMap *
           LoadTexture(model, links, mesh, material, aiTextureType_NORMALS, aiScene);
  flags |= MaterialFlagHasSpecularMap *
           LoadTexture(model, links, mesh, material, aiTextureType_SPECULAR, aiScene);
  flags |=
      MaterialFlagHasAlbedoMap *
      LoadTexture(model, links, mesh, material, aiTextureType_BASE_COLOR, aiScene);
  flags |= MaterialFlagHasRoughnessMap *
           LoadTexture(model, links, mesh, material, aiTextureType_DIFFUSE_ROUGHNESS,
                       aiScene);
  flags |= MaterialFlagHasMetallicMap *
           LoadTexture(model, links, mesh, material, aiTextureType_METALNESS, aiScene);
  flags |= MaterialFlagHasOpacityMap *
           LoadTexture(model, links, mesh, material, aiTextureType_OPACITY, aiScene);

  // Read material base color from assimp. Files hold it in linear light.
  bool has_color_texture =
      (flags & MaterialFlagHasTexture) || (flags & MaterialFlagHasAlbedoMap);
  if (!has_color_texture) {
    aiColor4D diffuse_color;
    if (material->Get(AI_MATKEY_COLOR_DIFFUSE, diffuse_color) == AI_SUCCESS) {
      mesh->mat->SetColorTint(glm::vec4(
          LinearToSrgb({diffuse_color.r, diffuse_color.g, diffuse_color.b}),
          diffuse_color.a));
    } else {
      aiColor4D base_color;
      if (material->Get(AI_MATKEY_BASE_COLOR, base_color) == AI_SUCCESS) {
        mesh->mat->SetColorTint(glm::vec4(
            LinearToSrgb({base_color.r, base_color.g, base_color.b}),
            base_color.a));
      }
    }
  }

  // Read PBR material factors from assimp (glTF roughness/metallic workflow)
  float roughness_factor;
  if (material->Get(AI_MATKEY_ROUGHNESS_FACTOR, roughness_factor) !=
      AI_SUCCESS) {
    roughness_factor = (flags & MaterialFlagHasRoughnessMap) ? 1.0f : 0.5f;
  }
  float metallic_factor;
  if (material->Get(AI_MATKEY_METALLIC_FACTOR, metallic_factor) != AI_SUCCESS) {
    metallic_factor = (flags & MaterialFlagHasMetallicMap) ? 1.0f : 0.0f;
  }
  mesh->mat->SetProperty("roughness", roughness_factor);
  mesh->mat->SetProperty("metallic", metallic_factor);

  float specular_factor;
  if (material->Get(AI_MATKEY_SPECULAR_FACTOR, specular_factor) != AI_SUCCESS) {
    specular_factor = (flags & MaterialFlagHasSpecularMap) ? 1.0f : 0.08f;
  }
  mesh->mat->SetProperty("specular", specular_factor);

  int two_sided = 0;
  if (material->Get(AI_MATKEY_TWOSIDED, two_sided) == AI_SUCCESS && two_sided) {
    mesh->mat->double_sided = true;
  }
  // Materials with opacity maps are typically double-sided (hair, skirts, etc.)
  if (mesh->mat->opacity_map.HasTexture()) {
    mesh->mat->double_sided = true;
  }

  for (unsigned int i = 0; i < aiMesh->mNumVertices; i++) {
    Vertex3D vertex{};
    glm::vec3 vector;
    vector.x = aiMesh->mVertices[i].x;
    vector.y = aiMesh->mVertices[i].y;
    vector.z = aiMesh->mVertices[i].z;
    vertex.ppos = vector;

    vector.x = aiMesh->mNormals[i].x;
    vector.y = aiMesh->mNormals[i].y;
    vector.z = aiMesh->mNormals[i].z;
    vertex.SetNormal(vector);

    if (aiMesh->mTextureCoords[0]) {
      glm::vec2 vec;
      vec.x = aiMesh->mTextureCoords[0][i].x;
      vec.y = aiMesh->mTextureCoords[0][i].y;
      vertex.uv = vec;
    } else {
      vertex.uv = glm::vec2(0.0f, 0.0f);
    }

    if (aiMesh->mColors[0]) {
      vertex.SetColor({aiMesh->mColors[0][i].r, aiMesh->mColors[0][i].g,
                       aiMesh->mColors[0][i].b});
    } else {
      vertex.SetColor({1.0f, 1.0f, 1.0f});
    }

    if (aiMesh->mTangents) {
      const aiVector3D& along = aiMesh->mTangents[i];
      const aiVector3D& up = aiMesh->mBitangents[i];
      vertex.SetTangents({along.x, along.y, along.z}, {up.x, up.y, up.z});
    }

    vertices.push_back(vertex);
  }

  // Bone weights
  if (aiMesh->mNumBones > 0) {
    model.has_skeleton = true;
    for (uint32_t b = 0; b < aiMesh->mNumBones; b++) {
      aiBone* bone = aiMesh->mBones[b];
      std::string bone_name = bone->mName.C_Str();

      int32_t bone_index;
      auto it = model.skeleton.bone_name_to_index.find(bone_name);
      if (it != model.skeleton.bone_name_to_index.end()) {
        bone_index = it->second;
      } else {
        bone_index = static_cast<int32_t>(model.skeleton.bones.size());
        BoneInfo bone_info;
        bone_info.name = bone_name;
        bone_info.inverse_bind_matrix = ConvertMatrix(bone->mOffsetMatrix);
        model.skeleton.bones.push_back(bone_info);
        model.skeleton.bone_name_to_index[bone_name] = bone_index;
      }

      for (uint32_t w = 0; w < bone->mNumWeights; w++) {
        uint32_t vid = bone->mWeights[w].mVertexId;
        float weight = bone->mWeights[w].mWeight;

        auto& v = vertices[vid];
        for (int s = 0; s < 4; s++) {
          if (v.bone_weights[s] == 0) {
            v.SetBone(s, bone_index, weight);
            break;
          }
        }
      }
    }
  }

  for (unsigned int i = 0; i < aiMesh->mNumFaces; i++) {
    aiFace face = aiMesh->mFaces[i];
    for (unsigned int j = 0; j < face.mNumIndices; j++) {
      indices.push_back(face.mIndices[j]);
    }
  }

  mesh->vertices = std::move(vertices);
  mesh->indices = std::move(indices);
  mesh->model_path = model.model_path;

  return mesh;
}

static void ProcessNode(Model& model, AssetLinks& links, aiNode* node,
                        const aiScene& scene,
                        std::vector<std::shared_ptr<Mesh>>& meshes,
                        std::unordered_map<aiMesh*, int32_t>& mesh_cache,
                        int32_t parent_node_index) {
  int32_t node_index = static_cast<int32_t>(model.node_hierarchy.nodes.size());

  NodeInfo node_info;
  node_info.name = node->mName.C_Str();
  node_info.parent_index = parent_node_index;
  node_info.local_transform = ConvertMatrix(node->mTransformation);
  node_info.bone_index = -1;

  model.node_hierarchy.node_name_to_index[node_info.name] = node_index;

  for (uint32_t i = 0; i < node->mNumMeshes; i++) {
    aiMesh* mesh_ptr = scene.mMeshes[node->mMeshes[i]];
    auto cached = mesh_cache.find(mesh_ptr);
    if (cached != mesh_cache.end()) {
      node_info.mesh_indices.push_back(cached->second);
      continue;
    }
    std::shared_ptr<Mesh> mesh = ProcessMesh(model, links, mesh_ptr, scene);
    if (mesh == nullptr) {
      continue;
    }
    mesh->node_index = node_index;
    int32_t mesh_index = static_cast<int32_t>(meshes.size());
    meshes.push_back(mesh);
    mesh_cache[mesh_ptr] = mesh_index;
    node_info.mesh_indices.push_back(mesh_index);
  }

  for (uint32_t i = 0; i < node->mNumChildren; i++) {
    node_info.children.push_back(-1);
  }

  model.node_hierarchy.nodes.push_back(std::move(node_info));

  for (uint32_t i = 0; i < node->mNumChildren; i++) {
    int32_t child_index =
        static_cast<int32_t>(model.node_hierarchy.nodes.size());
    model.node_hierarchy.nodes[node_index].children[i] = child_index;
    ProcessNode(model, links, node->mChildren[i], scene, meshes, mesh_cache,
                node_index);
  }
}

// Links each node to the bone it moves and each bone to the bone above it.
// A rig needs this with or without animation clips.
static void LinkBones(Model& model) {
  for (auto& bone : model.skeleton.bones) {
    auto node_it = model.node_hierarchy.node_name_to_index.find(bone.name);
    if (node_it != model.node_hierarchy.node_name_to_index.end()) {
      int32_t node_idx = node_it->second;
      model.node_hierarchy.nodes[node_idx].bone_index =
          model.skeleton.bone_name_to_index[bone.name];
      int32_t parent_node = model.node_hierarchy.nodes[node_idx].parent_index;
      while (parent_node >= 0) {
        auto parent_bone_it = model.skeleton.bone_name_to_index.find(
            model.node_hierarchy.nodes[parent_node].name);
        if (parent_bone_it != model.skeleton.bone_name_to_index.end()) {
          bone.parent_index = parent_bone_it->second;
          break;
        }
        parent_node = model.node_hierarchy.nodes[parent_node].parent_index;
      }
    }
  }
}

static void ExtractAnimations(Model& model, const aiScene& scene) {
  if (scene.mNumAnimations == 0) {
    return;
  }
  model.has_animations = true;

  for (uint32_t a = 0; a < scene.mNumAnimations; a++) {
    aiAnimation* anim = scene.mAnimations[a];
    AnimationClip clip;
    clip.name = anim->mName.C_Str();
    clip.duration = static_cast<float>(anim->mDuration);
    clip.ticks_per_second = anim->mTicksPerSecond > 0
                                ? static_cast<float>(anim->mTicksPerSecond)
                                : 25.0f;

    for (uint32_t c = 0; c < anim->mNumChannels; c++) {
      aiNodeAnim* chan = anim->mChannels[c];
      AnimationChannel ch;
      ch.node_name = chan->mNodeName.C_Str();

      ch.position_keys.reserve(chan->mNumPositionKeys);
      for (uint32_t k = 0; k < chan->mNumPositionKeys; k++) {
        ch.position_keys.push_back(
            {static_cast<float>(chan->mPositionKeys[k].mTime),
             glm::vec3(chan->mPositionKeys[k].mValue.x,
                       chan->mPositionKeys[k].mValue.y,
                       chan->mPositionKeys[k].mValue.z)});
      }

      ch.rotation_keys.reserve(chan->mNumRotationKeys);
      for (uint32_t k = 0; k < chan->mNumRotationKeys; k++) {
        ch.rotation_keys.push_back(
            {static_cast<float>(chan->mRotationKeys[k].mTime),
             glm::quat(chan->mRotationKeys[k].mValue.w,
                       chan->mRotationKeys[k].mValue.x,
                       chan->mRotationKeys[k].mValue.y,
                       chan->mRotationKeys[k].mValue.z)});
      }

      ch.scale_keys.reserve(chan->mNumScalingKeys);
      for (uint32_t k = 0; k < chan->mNumScalingKeys; k++) {
        ch.scale_keys.push_back(
            {static_cast<float>(chan->mScalingKeys[k].mTime),
             glm::vec3(chan->mScalingKeys[k].mValue.x,
                       chan->mScalingKeys[k].mValue.y,
                       chan->mScalingKeys[k].mValue.z)});
      }

      clip.channels.push_back(std::move(ch));
    }

    model.animation_clips.push_back(std::move(clip));
  }
}

}  // namespace wiesel
