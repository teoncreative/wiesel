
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

#include "w_pch.h"

#include <stb_image.h>

#include "rendering/w_buffer.h"
#include "rendering/w_camera.h"
#include "rendering/w_command.h"
#include "rendering/w_deletion_queue.h"
#include "rendering/w_descriptor.h"
#include "rendering/w_instance_slice.h"
#include "rendering/w_mesh.h"
#include "rendering/w_mesh_renderer.h"
#include "rendering/w_sprite.h"
#include "rendering/w_texture.h"
#include "scene/w_components.h"
#include "scene/w_light_clusters.h"
#include "scene/w_lights.h"
#include "util/w_color.h"
#include "rendering/w_mesh_lod.h"
#include "util/w_utils.h"
#include "w_pipeline.h"
#include "w_sampler.h"
#include "w_shader.h"
#include "w_skybox.h"
#include "window/w_window.h"

namespace wiesel {

class AccelerationStructureManager;
class TransientResourcePool;

struct ShadowPipelinePushConstant {
  int cascade_index;
};

template <typename T>
class Setting {
 public:
  Setting(T v) : value(v), change_hook(nullptr) {}

  void SetHook(bool* ptr) { change_hook = ptr; }

  T Get() { return value; }

  Setting& operator=(const T& new_val) {
    SetValue(new_val);
    return *this;
  }

  operator T() const { return value; }

  struct Proxy {
    Setting* owner;
    T old_value;

    operator T*() { return &owner->value; }

    ~Proxy() {
      if (owner->change_hook && old_value != owner->value) {
        *owner->change_hook = true;
      }
    }
  };

  Proxy operator&() { return Proxy{this, value}; }

 private:
  void SetValue(const T& new_val) {
    if (value == new_val) {
      return;
    }

    value = new_val;

    if (change_hook) {
      *change_hook = true;
    }
  }

  T value;
  bool* change_hook;
};

// The scene is drawn in linear light and may be brighter than the screen.
// ToneMapFeature turns it into the colors of the screen, everything after it
// (FXAA, billboards, canvases, debug shapes) works with those.
inline constexpr VkFormat kSceneColorFormat = VK_FORMAT_R16G16B16A16_SFLOAT;

struct RendererOptions {
  // Pass enable/disable - no pipeline recreation needed
  Setting<bool> ssao_enabled = true;
  Setting<bool> bloom_enabled = true;
  Setting<bool> motion_blur_enabled = false;
  Setting<bool> only_ssao = false;
  Setting<int> debug_cascades = 0;  // 0=off, 1=cascades, 2=material
  Setting<bool> show_colliders = false;
  Setting<bool> show_bounds = false;
  Setting<bool> show_triggers = false;
  Setting<bool> show_reverb_zones = false;
  Setting<bool> show_cameras = true;
  Setting<bool> show_billboards = true;
  Setting<bool> shadows_enabled = true;
  Setting<bool> rt_shadows_enabled = true;
  // Effects with a lights module light up what is around them.
  Setting<bool> particle_lights_enabled = true;
  // Fog in the air, for scenes that have any: 0 is off, 1 low, 2 high.
  Setting<int> fog_quality = 2;

  // Requires pipeline recreation
  Setting<bool> wireframe_enabled = false;
  Setting<SamplingMode> msaa_mode = SamplingMode::DISABLED;
  // Requires swap-chain recreation
  Setting<bool> vsync = false;

  // Anti-aliasing mode (mutually exclusive: None, FXAA, TAA)
  Setting<AntiAliasingMode> aa_mode = AntiAliasingMode::None;

  // Ambient occlusion: how far around a point it looks for occluders, in
  // world units, the depth tolerance that keeps a surface from shading
  // itself, and the contrast of the result.
  Setting<float> ssao_radius = 1.5f;
  Setting<float> ssao_bias = 0.002f;
  Setting<float> ssao_strength = 1.5f;

  // Smooth surfaces mirror what is on the screen: how far away they look, in
  // world units, up to which roughness, and how strongly. 1 is what the
  // material asks for.
  Setting<bool> reflections_enabled = false;
  Setting<float> reflection_distance = 20.0f;
  Setting<float> reflection_max_roughness = 0.6f;
  Setting<float> reflection_strength = 1.0f;

  // Effect parameters - push constants, updated every frame
  Setting<float> exposure = 1.0f;
  Setting<float> bloom_threshold = 0.9f;
  Setting<float> bloom_intensity = 0.0f;
  Setting<float> bloom_scatter = 0.7f;
  Setting<glm::vec3> bloom_tint = glm::vec3(1.0f);
  Setting<float> bloom_clamp = 65535.0f;
  Setting<bool> bloom_high_quality = false;
  // Only what asks for it glows, instead of whatever is brighter than the
  // threshold: meshes through Surface.glow, particle effects and lines
  // through their glow setting.
  Setting<bool> bloom_selective = false;

  // Whether this frame's bloom is the selective one. The passes that draw
  // what can ask then write what it sends to bloom.
  bool SelectiveBloom() const { return bloom_enabled && bloom_selective; }
  Setting<float> motion_blur_strength = 1.0f;
  Setting<int> motion_blur_samples = 8;

  // Toon pass: posterized shading with outlines at depth and normal edges
  Setting<bool> toon_enabled = false;
  Setting<int> toon_bands = 4;
  Setting<float> toon_edge_threshold = 0.1f;
  Setting<float> toon_edge_strength = 0.8f;

  // Scene ambient
  glm::vec3 ambient_color = {1.0f, 1.0f, 1.0f};
  float ambient_intensity = 0.3f;

  // IBL
  Setting<bool> ibl_enabled = true;

  // Quality
  Setting<int> shadow_map_resolution = WIESEL_SHADOWMAP_DIM;
  Setting<int> anisotropic_filtering = 16;
  // How many of the largest mip levels of a texture stay out of memory. 0 is
  // the whole texture. Only for textures that have mip levels.
  Setting<int> texture_quality = 0;
  Setting<int> character_texture_quality = 0;  // see TextureGroup
  // Size of the scene relative to the screen, per axis. The UI keeps the size
  // of the screen.
  Setting<float> render_scale = 1.0f;
  // How many pixels the outline of a simplified mesh may be off. 0 always
  // draws the full mesh.
  Setting<float> lod_pixel_error = 1.0f;
};

class GpuTimer;
struct TextureImage;

struct RendererProperties {};

struct RenderStats {
  // Total vkCmdDraw* commands submitted this frame (batched + non-batched).
  uint32_t draw_calls = 0;
  // Subset of draw_calls where instance_count > 1 (true instanced batches).
  uint32_t instanced_draw_calls = 0;
  // Subset of draw_calls with instance_count == 1 (single-mesh draws: skinned,
  // billboards, debug, UI, etc).
  uint32_t single_draw_calls = 0;
  // Sum of instance_count across every mesh draw this frame. A plain draw
  // contributes 1; an instanced batch of N contributes N.
  uint32_t total_instances = 0;
  // Number of per-entity draws saved by instancing: total_instances - mesh
  // draw_calls that went through a mesh pass. Represents CPU submission work
  // avoided.
  uint32_t saved_by_batching = 0;
  uint32_t vertices = 0;
  uint32_t triangles = 0;
  uint32_t meshes = 0;
  uint32_t models = 0;
  uint32_t swap_chain_images = 0;
  uint32_t frames_in_flight = 0;

  // GPU memory (VMA)
  uint64_t gpu_memory_used = 0;
  uint64_t gpu_memory_budget = 0;
  uint32_t gpu_allocation_count = 0;
  uint32_t gpu_allocations_per_second = 0;

  // Texture-specific memory tracking
  uint64_t texture_memory = 0;
  uint32_t texture_count = 0;

  // Deletion queue
  uint32_t deletion_queue_pending = 0;

  void Reset() {
    draw_calls = 0;
    instanced_draw_calls = 0;
    single_draw_calls = 0;
    total_instances = 0;
    saved_by_batching = 0;
    vertices = 0;
    triangles = 0;
    meshes = 0;
    models = 0;
  }
};

class Renderer {
 public:
  explicit Renderer(std::shared_ptr<AppWindow> window);
  ~Renderer();

  void Initialize(const RendererProperties&& props);

  // Add debug_name parameters to more functions
  // I want it to be more granular, than what it currently is.
  // Currently very lazy to do more than absolutely necessary.

  template <typename T>
  std::shared_ptr<MemoryBuffer> CreateVertexBuffer(
      const std::string& debug_name, std::vector<T> vertices);

  // A buffer with all `parts` one after the other, in memory that this side
  // writes and the graphics card reads. For data that is used a few times:
  // slower to read than CreateVertexBuffer, but there is no copy to wait for.
  std::shared_ptr<MemoryBuffer> CreateHostBuffer(
      const std::string& debug_name, VkBufferUsageFlags usage,
      std::initializer_list<std::span<const std::byte>> parts);

  std::shared_ptr<IndexBuffer> CreateIndexBuffer(const std::string& debug_name,
                                                 std::vector<Index> indices);

  std::shared_ptr<UniformBuffer> CreateUniformBuffer(
      const std::string& debug_name, VkDeviceSize size);
  std::shared_ptr<UniformBuffer> CreateStorageBuffer(
      const std::string& debug_name, VkDeviceSize size);

  // Reserves `count` entries in the current frame's slice of the global
  // instance SSBO. `out_first` is the first_instance to draw with, so that
  // gl_InstanceIndex matches the SSBO index, and `out_ptr` is where to write
  // them. False when the slice is full: skip the draw. The buffer grows at
  // the start of the next frame, never in the middle of one.
  bool ReserveInstanceRange(uint32_t count, uint32_t& out_first,
                            struct MatricesUniformData*& out_ptr);

  // The global instance storage buffer used by all mesh pipelines.
  std::shared_ptr<UniformBuffer> GetInstanceStorageBuffer() const {
    return instance_storage_buffer_;
  }

  // Called by instanced draw paths to account for a batched draw.
  void UpdateDrawStats(const struct Mesh& mesh, uint32_t instance_count,
                       uint32_t lod);

  // The level of a mesh the current camera needs, see wiesel::SelectLod.
  uint32_t SelectLod(const struct Mesh& mesh, const AABB& bounds,
                     const glm::mat4& model) const;

  // Outputs needed to route a mesh renderer through the batcher.
  struct MeshDrawPrep {
    std::shared_ptr<class Mesh> mesh;
    std::shared_ptr<class Material> material;
    std::shared_ptr<class DescriptorSet> geometry_descriptor;
    std::shared_ptr<class DescriptorSet> shadow_descriptor;
    // Blended material: drawn by the transparent pass, alpha tested in shadows.
    bool transparent = false;
  };

  // Ensures the mesh renderer's GPU resources exist, refreshes its material
  // descriptors if any textures changed, and returns the handles needed for
  // drawing. Returns false if the model handle is invalid.
  bool PrepareMesh(MeshRendererComponent& mr, MeshDrawPrep& out);
  bool PrepareMesh(SkinnedMeshRendererComponent& mr, MeshDrawPrep& out);

  void SetupCameraComponent(CameraComponent& component);

  std::shared_ptr<Texture> CreateBlankTexture(const std::string& debug_name);
  std::shared_ptr<Texture> CreateBlankTexture(
      const std::string& debug_name, const TextureProps& texture_props,
      const SamplerProps& sampler_props);
  std::shared_ptr<Texture> CreateTexture(const std::string& path,
                                         const TextureProps& texture_props,
                                         const SamplerProps& sampler_props);
  std::shared_ptr<Texture> CreateTexture(void* buffer, size_t size_per_pixel,
                                         const TextureProps& texture_props,
                                         const SamplerProps& sampler_props);
  // From `first_level` on. A device that cannot read the compressed format
  // gets the picture without compression.
  std::shared_ptr<Texture> CreateTexture(const TextureImage& image, bool srgb,
                                         uint32_t first_level,
                                         const SamplerProps& sampler_props);
  // `pixels` has the levels from the largest on, each with its six sides in
  // the order of SkyPicture.
  std::shared_ptr<Texture> CreateCubemapTexture(std::span<const uint8_t> pixels,
                                                VkFormat format, uint32_t size,
                                                uint32_t levels);
  VkSampler CreateTextureSampler(uint32_t mip_levels,
                                 const SamplerProps& props);

  std::shared_ptr<AttachmentTexture> CreateAttachmentTexture(
      const AttachmentTextureProps& props);

  void SetAttachmentTextureBuffer(std::shared_ptr<AttachmentTexture> texture,
                                  const void* buffer, size_t size_per_pixel);

  std::shared_ptr<DescriptorSet> CreateMeshDescriptors(
      std::shared_ptr<Material> material);

  std::shared_ptr<DescriptorSet> CreateShadowMeshDescriptors(
      std::shared_ptr<Material> material);

  std::shared_ptr<DescriptorSet> CreateGlobalDescriptors(
      CameraComponent& camera);
  std::shared_ptr<DescriptorSet> CreateShadowGlobalDescriptors(
      CameraComponent& camera);
  std::shared_ptr<DescriptorSet> CreateBoneDescriptors(
      std::shared_ptr<UniformBuffer> bone_ubo);

  std::shared_ptr<DescriptorSet> CreateDescriptors(
      std::shared_ptr<AttachmentTexture> texture);
  std::shared_ptr<DescriptorSet> CreateSkyboxDescriptors(
      std::shared_ptr<Texture> texture);

  void DestroyDescriptorLayout(DescriptorSetLayout& layout);

  void RecreatePipeline(std::shared_ptr<Pipeline> pipeline);

  std::shared_ptr<Shader> CreateShader(ShaderProperties properties);
  // As CreateShader, for source the engine did not write: null with the
  // compiler's messages in `log` instead of a throw.
  std::shared_ptr<Shader> TryCreateShader(ShaderProperties properties,
                                          std::string* log);

  void SetClearColor(float r, float g, float b, float a = 1.0f);
  void SetClearColor(const Colorf& color);
  WIESEL_GETTER_FN Colorf& GetClearColor();

  WIESEL_GETTER_FN RendererOptions& options() { return options_; }

  // The point lights of the frame, with the range they shine.
  WIESEL_GETTER_FN const std::vector<LightPoint>& point_lights() const {
    return point_lights_;
  }

  WIESEL_GETTER_FN LightsUniformData& lights_data() {
    return lights_uniform_data_;
  }

  void SetRecreatePipeline(bool value) { recreate_pipeline_ = value; }

  WIESEL_GETTER_FN bool IsRecreatePipeline() const {
    return recreate_pipeline_;
  }

  WIESEL_GETTER_FN bool NeedsRecreateResources() const {
    return recreate_resources_;
  }

  void SetRecreateResources(bool value) { recreate_resources_ = value; }

  // Goes up when the instance buffer is replaced by a larger one. Mesh
  // descriptors built before that point at the old buffer.
  uint32_t GetInstanceBufferGeneration() const {
    return instance_buffer_generation_;
  }

  void ClearRecreateResources() { recreate_resources_ = false; }


  WIESEL_GETTER_FN VkDevice GetLogicalDevice();

  // Pipelines that are built again, such as after a render option changes,
  // are found in here.
  WIESEL_GETTER_FN VkPipelineCache pipeline_cache() const {
    return pipeline_cache_;
  }

  WIESEL_GETTER_FN struct VmaAllocator_T* GetAllocator() {
    return vma_allocator_;
  }

  WIESEL_GETTER_FN float GetAspectRatio() const { return aspect_ratio_; }

  WIESEL_GETTER_FN const WindowSize& GetWindowSize() const {
    return window_size_;
  }

  WIESEL_GETTER_FN const VkExtent2D& GetExtent() const { return extent_; }

  WIESEL_GETTER_FN const uint32_t GetGraphicsQueueFamilyIndex() const {
    return queue_family_indices_.graphics_family.value();
  }

  WIESEL_GETTER_FN const uint32_t GetPresentQueueFamilyIndex() const {
    return queue_family_indices_.present_family.value();
  }

  WIESEL_GETTER_FN const CommandBuffer& GetCommandBuffer() const {
    return *command_buffers_[current_frame_];
  }

  WIESEL_GETTER_FN const VkFormat GetSwapChainImageFormat() const {
    return swap_chain_image_format_;
  }

  WIESEL_GETTER_FN const std::shared_ptr<CameraData> GetCameraData() const {
    return camera_;
  }

  WIESEL_GETTER_FN const VkPhysicalDeviceProperties
  GetPhysicalDeviceProperties() const {
    return physical_device_properties_;
  }

  WIESEL_GETTER_FN const VkPhysicalDeviceFeatures
  GetPhysicalDeviceFeatures() const {
    return physical_device_features_;
  }

  WIESEL_GETTER_FN bool IsRayTracingSupported() const { return rt_supported_; }

  // Size in bytes of the largest memory heap on the device.
  uint64_t GetDeviceMemorySize() const;

  WIESEL_GETTER_FN const VkPhysicalDeviceRayTracingPipelinePropertiesKHR&
  GetRTProperties() const {
    return rt_pipeline_properties_;
  }

  WIESEL_GETTER_FN const VkPhysicalDeviceAccelerationStructurePropertiesKHR&
  GetASProperties() const {
    return rt_as_properties_;
  }

  // RT function pointer accessors
  PFN_vkCreateAccelerationStructureKHR vkCreateAccelerationStructureKHR()
      const {
    return pfn_vkCreateAccelerationStructureKHR_;
  }

  PFN_vkDestroyAccelerationStructureKHR vkDestroyAccelerationStructureKHR()
      const {
    return pfn_vkDestroyAccelerationStructureKHR_;
  }

  PFN_vkGetAccelerationStructureBuildSizesKHR
  vkGetAccelerationStructureBuildSizesKHR() const {
    return pfn_vkGetAccelerationStructureBuildSizesKHR_;
  }

  PFN_vkCmdBuildAccelerationStructuresKHR vkCmdBuildAccelerationStructuresKHR()
      const {
    return pfn_vkCmdBuildAccelerationStructuresKHR_;
  }

  PFN_vkGetAccelerationStructureDeviceAddressKHR
  vkGetAccelerationStructureDeviceAddressKHR() const {
    return pfn_vkGetAccelerationStructureDeviceAddressKHR_;
  }

  PFN_vkCreateRayTracingPipelinesKHR vkCreateRayTracingPipelinesKHR() const {
    return pfn_vkCreateRayTracingPipelinesKHR_;
  }

  PFN_vkGetRayTracingShaderGroupHandlesKHR
  vkGetRayTracingShaderGroupHandlesKHR() const {
    return pfn_vkGetRayTracingShaderGroupHandlesKHR_;
  }

  PFN_vkCmdTraceRaysKHR vkCmdTraceRaysKHR() const {
    return pfn_vkCmdTraceRaysKHR_;
  }

  WIESEL_GETTER_FN std::shared_ptr<AccelerationStructureManager> GetASManager()
      const {
    return as_manager_;
  }

  WIESEL_GETTER_FN const std::shared_ptr<Pipeline> GetPresentPipeline() const {
    return present_pipeline_;
  }

  WIESEL_GETTER_FN const std::shared_ptr<Texture>& GetBlankTexture() const {
    return blank_texture_;
  }

  WIESEL_GETTER_FN const std::shared_ptr<Sampler> GetDefaultLinearSampler()
      const {
    return default_linear_sampler_;
  }

  WIESEL_GETTER_FN const std::shared_ptr<Sampler> GetDefaultNearestSampler()
      const {
    return default_nearest_sampler_;
  }

  WIESEL_GETTER_FN const std::shared_ptr<MemoryBuffer> GetQuadIndexBuffer()
      const {
    return quad_index_buffer_;
  }

  WIESEL_GETTER_FN const std::shared_ptr<MemoryBuffer> GetQuadVertexBuffer()
      const {
    return quad_vertex_buffer_;
  }

  // Descriptor layout registry (used by RenderFeatures).
  // Registered layout names:
  //   "GeometryMesh", "GeometryOutput", "Global", "GlobalShadow",
  //   "ShadowMesh", "Bone", "Present", "Postprocess2Input",
  //   "SSAOGen", "SSAOBlur", "SSAOOutput", "TAA", "IBL",
  //   "CubemapSampler", "Skybox", "SpriteDraw"

  std::shared_ptr<DescriptorSetLayout> GetDescriptorLayout(
      const std::string& name) const;
  void RegisterDescriptorLayout(const std::string& name,
                                std::shared_ptr<DescriptorSetLayout> layout);

  WIESEL_GETTER_FN std::shared_ptr<DescriptorSet> GetIdentityBoneDescriptor()
      const {
    return identity_bone_descriptor_;
  }

  // Shared resource getters (used by RenderFeatures)

  WIESEL_GETTER_FN std::shared_ptr<AttachmentTexture> GetSSAONoise() const {
    return ssao_noise_;
  }

  WIESEL_GETTER_FN std::shared_ptr<UniformBuffer> GetSSAOKernelUniformBuffer()
      const {
    return ssao_kernel_uniform_buffer_;
  }

  WIESEL_GETTER_FN std::shared_ptr<UniformBuffer> GetCameraUniformBuffer()
      const {
    return camera_uniform_buffer_;
  }

  WIESEL_GETTER_FN std::shared_ptr<UniformBuffer> GetLightsUniformBuffer()
      const {
    return lights_uniform_buffer_;
  }

  VkFormat FindDepthFormat();
  VkFormat FindDepthStencilFormat();

  void SetViewport(VkExtent2D extent, VkCommandBuffer cmd = VK_NULL_HANDLE);
  void SetViewport(glm::vec2 extent, VkCommandBuffer cmd = VK_NULL_HANDLE);
  void SetViewport(glm::vec2 position, glm::vec2 extent,
                   VkCommandBuffer cmd = VK_NULL_HANDLE);
  void SetScissor(int x, int y, int width, int height,
                  VkCommandBuffer cmd = VK_NULL_HANDLE);

  // Draw mesh geometry only without material
  void DrawMeshSimple(VkCommandBuffer cmd, std::shared_ptr<Mesh> mesh,
                      std::shared_ptr<DescriptorSet> bone_descriptor = nullptr);

  void DrawMeshCmd(VkCommandBuffer cmd, std::shared_ptr<Mesh> mesh,
                   std::shared_ptr<DescriptorSet> mesh_descriptors,
                   std::shared_ptr<DescriptorSet> bone_descriptors,
                   std::shared_ptr<DescriptorSet> global_descriptors,
                   std::shared_ptr<DescriptorSet> ibl_descriptors,
                   uint32_t first_instance, uint32_t lod);

  // Per-entity mesh renderer draw (static meshes)
  void DrawMeshRenderer(
      MeshRendererComponent& mesh_renderer, const TransformComponent& transform,
      bool shadow_pass, bool transparent_pass = false,
      entt::entity entity_handle = entt::null,
      std::shared_ptr<DescriptorSet> ibl_descriptor = nullptr);
  // Per-entity mesh renderer draw (skinned/animated meshes)
  void DrawSkinnedMeshRenderer(
      SkinnedMeshRendererComponent& mesh_renderer,
      const TransformComponent& transform,
      const SkeletalAnimRuntime* skel_runtime, bool shadow_pass,
      bool transparent_pass = false, entt::entity entity_handle = entt::null,
      std::shared_ptr<DescriptorSet> ibl_descriptor = nullptr);
  void DrawSprite(SpriteRendererComponent& sprite,
                  const TransformComponent& transform);
  void DrawTexturedRect(glm::vec2 position, glm::vec2 size,
                        std::shared_ptr<Texture> texture, glm::vec4 tint,
                        glm::vec4 uv_rect,
                        std::shared_ptr<DescriptorSetLayout> layout,
                        uint32_t entity_id = 0);
  // The quad of a set of the layout "CanvasElement", with the bound pipeline.
  void DrawCanvasElement(const std::shared_ptr<DescriptorSet>& element,
                         VkCommandBuffer cmd = VK_NULL_HANDLE);
  void DrawSkybox(std::shared_ptr<Skybox> skybox);
  void DrawFullscreen(
      std::shared_ptr<Pipeline> pipeline,
      std::initializer_list<std::shared_ptr<DescriptorSet>> descriptors,
      VkCommandBuffer cmd = VK_NULL_HANDLE);
  void RequestEntityPick(
      uint32_t x, uint32_t y,
      std::shared_ptr<AttachmentTexture> entity_id_texture,
      std::shared_ptr<AttachmentTexture> fallback_entity_id_texture = nullptr);
  bool ExecuteEntityPick(entt::entity& out_entity, uint8_t& out_scene_index);

  // Saves what is on the screen after so many more frames as a PNG file.
  void SaveScreenshot(std::filesystem::path path, uint32_t frames_later = 0);

  // Every allocation on the GPU with its size, use and name, as JSON.
  std::string DescribeMemory() const;

  // Set the scene index used to tag entity IDs during rendering.
  // Must be called before rendering each scene.
  void SetCurrentSceneIndex(uint8_t index) { current_scene_index_ = index; }

  uint8_t GetCurrentSceneIndex() const { return current_scene_index_; }

  struct BufferWrite {
    VkBuffer buffer;
    const void* data;
    VkDeviceSize size;
  };

  // Writes into buffers when the GPU gets there. What was recorded before, for
  // an earlier frame or another camera of this one, still reads what was in
  // them, and what comes after reads the new content. `readers` and `access`
  // say who reads them and how. Not while rendering.
  static void RecordBufferWrites(VkCommandBuffer cmd,
                                 VkPipelineStageFlags2 readers,
                                 VkAccessFlags2 access,
                                 std::initializer_list<BufferWrite> writes);

  // Slot of the frame being recorded, below GetMaxFramesInFlight(). Data a
  // feature streams to the GPU each frame needs one copy per slot.
  uint32_t GetCurrentFrameIndex() const { return current_frame_; }

  static constexpr uint32_t GetMaxFramesInFlight() {
    return kMaxFramesInFlight;
  }

  // Frames rendered since startup.
  uint64_t GetFrameCounter() const { return frame_counter_; }

  GpuTimer& gpu_timer() { return *gpu_timer_; }

  void SetBoundPipeline(Pipeline* p) { bound_pipeline_ = p; }

  Pipeline* GetBoundPipeline() const { return bound_pipeline_; }

  const RenderStats& GetStats() const { return stats_; }

  DeletionQueue& GetDeletionQueue() { return deletion_queue_; }

  TransientResourcePool& GetTransientResourcePool();

  void BeginRender();
  void UpdateUniformData();

  bool BeginPresent();
  void EndPresent();

  void SetCameraData(std::shared_ptr<CameraData> camera);

  void RecreateSwapChain();

  // Wait for all GPU work to finish and flush the deletion queue.
  // Call before destroying resources that may still be in flight.
  void WaitForGPU();

  // Vulkan lets one thread use a queue at a time, and waiting for the device
  // uses every queue. Asset uploads submit from worker threads, so every
  // queue call holds the queue lock, and so does this wait. Never call
  // vkDeviceWaitIdle directly.
  void WaitDeviceIdle();

  // For code that reaches the queue on its own, like the ImGui backend.
  [[nodiscard]] std::unique_lock<std::mutex> LockQueues();

  void Cleanup();

  void CreateBuffer(VkDeviceSize size, VkBufferUsageFlags usage,
                    VkMemoryPropertyFlags properties, VkBuffer& buffer,
                    VmaAllocation& allocation, VkDeviceSize alignment = 0);

  void CopyBuffer(VkBuffer src_buffer, VkBuffer dst_buffer, VkDeviceSize size);
  void CopyBuffer(VkCommandBuffer cmd, VkBuffer src_buffer, VkBuffer dst_buffer,
                  VkDeviceSize size);
  void CopyBufferToImage(VkBuffer buffer, VkImage image, uint32_t width,
                         uint32_t height, VkDeviceSize base_offset = 0,
                         uint32_t layer = 0, uint32_t layer_count = 1);
  void CopyBufferToImage(VkCommandBuffer cmd, VkBuffer buffer, VkImage image,
                         uint32_t width, uint32_t height,
                         VkDeviceSize base_offset = 0, uint32_t layer = 0,
                         uint32_t layer_count = 1);

  void TransitionImageLayout(VkImage image, VkFormat format,
                             VkImageLayout old_layout, VkImageLayout new_layout,
                             uint32_t mip_levels, uint32_t base_layer = 0,
                             uint32_t layer_count = 1);

  void TransitionImageLayout(VkCommandBuffer command_buffer, VkImage image,
                             VkFormat format, VkImageLayout old_layout,
                             VkImageLayout new_layout, uint32_t mip_levels,
                             uint32_t base_layer, uint32_t layer_count);

  // Puts a target of the frame being recorded into the layout shaders sample
  // it in.
  void MakeReadable(AttachmentTexture& texture);

  void CreateImage(uint32_t width, uint32_t height, uint32_t mip_levels,
                   SamplingMode msaa_mode, VkFormat format,
                   VkImageTiling tiling, VkImageUsageFlags usage,
                   VkMemoryPropertyFlags properties, VkImage& image,
                   VmaAllocation& allocation, VkImageCreateFlags flags = 0,
                   uint32_t array_layers = 1);

  std::shared_ptr<ImageView> CreateImageView(
      VkImage image, VkFormat format, VkImageAspectFlags aspect_flags,
      uint32_t mip_levels, VkImageViewType view_type = VK_IMAGE_VIEW_TYPE_2D,
      uint32_t layer = 0, uint32_t layer_count = 1);

  // Create an image view for a specific mip level (used for per-mip rendering)
  std::shared_ptr<ImageView> CreateImageViewMip(
      VkImage image, VkFormat format, VkImageAspectFlags aspect_flags,
      uint32_t base_mip_level, uint32_t level_count = 1,
      VkImageViewType view_type = VK_IMAGE_VIEW_TYPE_2D, uint32_t layer = 0,
      uint32_t layer_count = 1);

  std::shared_ptr<ImageView> CreateImageView(
      std::shared_ptr<AttachmentTexture> image,
      VkImageViewType view_type = VK_IMAGE_VIEW_TYPE_2D, uint32_t layer = 0,
      uint32_t layer_count = 1);

  void SetObjectName(VkObjectType type, uint64_t handle, const char* name);

  SamplingMode GetHighestSamplingMode() const { return max_sampling_mode_; }

  const std::vector<SamplingMode>& GetSupportedSamplingModes() const {
    return supported_sampling_modes_;
  }

  // Create a transient command pool for background thread uploads.
  // Set it as active with SetThreadCommandPool() before doing GPU uploads
  // from a non-main thread, then clear it when done.
  VkCommandPool CreateTransientCommandPool();
  static void SetThreadCommandPool(VkCommandPool pool);

  static bool HasThreadCommandPool() {
    return tl_command_pool_ != VK_NULL_HANDLE;
  }

  // Batch upload mode: all single-time commands are recorded into one command
  // buffer and submitted together when EndBatchUpload is called.
  // This avoids per-texture/per-mesh GPU sync during model loading.
  // Staging buffers are deferred until the batch is flushed via DeferStagingCleanup.
  void BeginBatchUpload();
  void EndBatchUpload();
  void DeferStagingCleanup(VkBuffer buffer, VmaAllocation allocation);

  VkCommandBuffer BeginSingleTimeCommands();
  VkCommandBuffer BeginSingleTimeCommands(VkCommandPool pool);

  // Resolve command buffer: returns cmd if valid, otherwise current frame's buffer
  VkCommandBuffer ResolveCmd(VkCommandBuffer cmd = VK_NULL_HANDLE) {
    if (cmd != VK_NULL_HANDLE) {
      return cmd;
    }
    return command_buffers_[current_frame_]->handle_;
  }

  void EndSingleTimeCommands(VkCommandBuffer commandBuffer);
  void EndSingleTimeCommands(VkCommandBuffer commandBuffer, VkCommandPool pool);

  VkFormat FindSupportedFormat(const std::vector<VkFormat>& candidates,
                               VkImageTiling tiling,
                               VkFormatFeatureFlags features);
  bool HasStencilComponent(VkFormat format);
  bool IsIntegerColorFormat(VkFormat format);

 private:
  void CreateVulkanInstance();
  // Ends the program, with the reason in the log and on the screen of a phone.
  [[noreturn]] void FailToPresent(const char* what, VkResult result);
  void LoadInstanceExtensions();
  void CreateSurface();
  void PickPhysicalDevice();
  void CreateLogicalDevice();
  void InitMemoryAllocator();
  void LoadDeviceExtensions();
  void CreateDescriptorLayouts();
  void CreateSwapChain();
  void CreatePresentGraphicsPipelines();
  void CreateCommandPools();
  void CreateCommandBuffers();
  void CreatePermanentResources();
  void CreateSyncObjects();
  void CreateGlobalUniformBuffers();
  void CreateInstanceStorageBuffer();
  void CleanupPresentGraphics();
  void CleanupDescriptorLayouts();
  void CleanupGlobalUniformBuffers();
  int32_t RateDeviceSuitability(VkPhysicalDevice device);
  bool IsDeviceSuitable(VkPhysicalDevice device);
  VkSurfaceFormatKHR ChooseSwapSurfaceFormat(
      const std::vector<VkSurfaceFormatKHR>& available_formats);
  VkPresentModeKHR ChooseSwapPresentMode(
      const std::vector<VkPresentModeKHR>& available_present_modes);
  VkExtent2D ChooseSwapExtent(const VkSurfaceCapabilitiesKHR& capabilities);
  bool CheckDeviceExtensionSupport(VkPhysicalDevice device);
  SwapChainSupportDetails QuerySwapChainSupport(VkPhysicalDevice device);

  struct StagingResource {
    VkBuffer buffer;
    VmaAllocation allocation;
  };

  static thread_local VkCommandPool tl_command_pool_;
  static thread_local VkCommandBuffer tl_batch_cmd_;
  static thread_local bool tl_batch_active_;
  static thread_local std::vector<StagingResource> tl_deferred_staging_;
  uint32_t FindMemoryType(uint32_t typeFilter,
                          VkMemoryPropertyFlags properties);

  std::vector<const char*> GetRequiredExtensions();
  QueueFamilyIndices FindQueueFamilies(VkPhysicalDevice device);

  void GenerateMipmaps(VkImage image, VkFormat image_format, int32_t tex_width,
                       int32_t tex_height, uint32_t mip_levels);
  void GenerateMipmaps(VkCommandBuffer cmd, VkImage image,
                       VkFormat image_format, int32_t tex_width,
                       int32_t tex_height, uint32_t mip_levels);

#ifdef VULKAN_VALIDATION
  bool CheckValidationLayerSupport();
  void SetupDebugMessenger();
  VkResult CreateDebugUtilsMessengerEXT(
      VkInstance instance,
      const VkDebugUtilsMessengerCreateInfoEXT* pCreateInfo,
      const VkAllocationCallbacks* pAllocator,
      VkDebugUtilsMessengerEXT* pDebugMessenger);
  void PopulateDebugMessengerCreateInfo(
      VkDebugUtilsMessengerCreateInfoEXT& createInfo);
  void DestroyDebugUtilsMessengerEXT(VkInstance instance,
                                     VkDebugUtilsMessengerEXT debugMessenger,
                                     const VkAllocationCallbacks* pAllocator);
#endif

  void CreateTracy();

  TracyVkCtx GetTracyCtx() const { return tracy_ctx_; }

 private:
  friend class ImGuiLayer;
  friend class RenderGraph;
  friend class Mesh;
  friend class Scene;
  friend class SceneManager;
  friend class CommandBuffer;
  friend class AccelerationStructureManager;
  friend class Application;

#ifdef VULKAN_VALIDATION
  std::vector<const char*> validation_layers_;
  VkDebugUtilsMessengerEXT debug_messenger_{};
#endif
  std::vector<const char*> device_extensions_;

  bool initialized_;
  std::shared_ptr<AppWindow> window_;
  VkInstance instance_{};
  VkPhysicalDevice physical_device_ = VK_NULL_HANDLE;
  VkDevice logical_device_{};
  VkPipelineCache pipeline_cache_ = VK_NULL_HANDLE;
  struct VmaAllocator_T* vma_allocator_ = nullptr;
  VkSurfaceKHR surface_{};
  VkQueue graphics_queue_{};
  VkQueue present_queue_{};
  std::mutex queue_mutex_;
  VkSwapchainKHR swap_chain_{};
  bool swap_chain_created_;

  uint32_t image_index_;
  VkFormat swap_chain_image_format_;
  std::shared_ptr<AttachmentTexture> swap_chain_texture_;

  VkExtent2D extent_{};

  static constexpr uint32_t kMaxFramesInFlight = 2;
  uint32_t current_frame_ = 0;
  uint64_t frame_counter_ = 0;

  // VMA allocation rate tracking
  uint32_t prev_alloc_count_ = 0;
  float alloc_rate_timer_ = 0.0f;
  uint32_t alloc_rate_accumulator_ = 0;

  std::shared_ptr<CommandPool> command_pool_;
  std::vector<std::shared_ptr<CommandBuffer>> command_buffers_;

  std::vector<VkSemaphore> image_available_semaphores_;
  std::vector<VkSemaphore> render_finished_semaphores_;
  std::vector<VkSemaphore>
      render_order_semaphores_;  // Cross-frame GPU serialization
  std::vector<VkFence> fences_;

  float_t aspect_ratio_;
  WindowSize window_size_;
  Colorf clear_color_;
  std::shared_ptr<UniformBuffer> lights_uniform_buffer_;
  LightsUniformData lights_uniform_data_;
  std::shared_ptr<UniformBuffer> point_light_buffer_;
  std::vector<LightPoint> point_lights_;
  std::shared_ptr<UniformBuffer> light_cluster_buffer_;
  LightClusters light_clusters_;
  std::shared_ptr<UniformBuffer> camera_uniform_buffer_;
  std::shared_ptr<UniformBuffer> shadow_camera_uniform_buffer_;
  std::shared_ptr<UniformBuffer> ssao_kernel_uniform_buffer_;

  // Global per-instance SSBO. Layout is 2 contiguous slices (one per
  // frame-in-flight). The current frame writes into its slice, and draw
  // commands use firstInstance = slice_base + batch_offset so gl_InstanceIndex
  // inside the shader matches the SSBO index.
  std::shared_ptr<UniformBuffer> instance_storage_buffer_;
  InstanceSliceAllocator instance_slices_;
  bool instance_overflow_logged_ = false;
  CameraUniformData camera_uniform_data_;
  ShadowMapMatricesUniformData shadow_camera_uniform_data_;
  SSAOKernelUniformData ssao_kernel_uniform_data_;
  RendererOptions options_;
  bool recreate_pipeline_;
  bool recreate_swap_chain_;
  bool recreate_resources_ = false;
  bool reload_textures_ = false;
  uint32_t instance_buffer_generation_ = 0;

  std::shared_ptr<CameraData> camera_;
  LodView lod_view_;
  glm::vec2 viewport_size_;

  std::unordered_map<std::string, std::shared_ptr<DescriptorSetLayout>>
      descriptor_layouts_;

  // Entity picking readback
  VkBuffer pick_staging_buffer_ = VK_NULL_HANDLE;
  VmaAllocation pick_staging_alloc_ = VK_NULL_HANDLE;
  bool pick_pending_ = false;

  struct Screenshot {
    std::filesystem::path path;
    uint32_t frames_left;
    VkBuffer buffer = VK_NULL_HANDLE;
    VmaAllocation allocation = VK_NULL_HANDLE;
  };
  std::optional<Screenshot> screenshot_;

  // At the end of the commands of a frame and after they were submitted.
  void RecordScreenshot(VkCommandBuffer cmd);
  void WriteScreenshot();

  RenderStats stats_;
  std::unique_ptr<GpuTimer> gpu_timer_;
  uint8_t current_scene_index_ = 0;
  uint32_t pick_x_ = 0;
  uint32_t pick_y_ = 0;
  std::shared_ptr<AttachmentTexture> pick_entity_id_image_;
  std::shared_ptr<AttachmentTexture> pick_fallback_image_;

  std::shared_ptr<UniformBuffer> identity_bone_ubo_;
  std::shared_ptr<DescriptorSet> identity_bone_descriptor_;

  // Currently bound pipeline, set by Pipeline::Bind(), used by Draw*
  Pipeline* bound_pipeline_ = nullptr;

  std::shared_ptr<Pipeline> present_pipeline_;
  std::shared_ptr<AttachmentTexture> present_color_image_;
  std::shared_ptr<AttachmentTexture> present_depth_stencil_;

  std::shared_ptr<Sampler> default_linear_sampler_;
  std::shared_ptr<Sampler> default_nearest_sampler_;
  std::shared_ptr<Sampler> shadow_sampler_;
  std::shared_ptr<Texture> blank_texture_;
  std::shared_ptr<MemoryBuffer> quad_vertex_buffer_;
  std::shared_ptr<IndexBuffer> quad_index_buffer_;
  std::shared_ptr<AttachmentTexture> ssao_noise_;

  QueueFamilyIndices queue_family_indices_;
  SwapChainSupportDetails swap_chain_details_;
  VkPhysicalDeviceProperties physical_device_properties_;
  VkPhysicalDeviceFeatures physical_device_features_;
  std::vector<std::string> shader_features_;

  SamplingMode max_sampling_mode_;
  std::vector<SamplingMode> supported_sampling_modes_;

  TracyVkCtx tracy_ctx_;
  PFN_vkSetDebugUtilsObjectNameEXT pfn_set_debug_utils_object_name_ext_ =
      nullptr;
  PFN_vkCreateDebugUtilsMessengerEXT pfn_create_debug_utils_messenger_ext_ =
      nullptr;
  PFN_vkDestroyDebugUtilsMessengerEXT pfn_destroy_debug_utils_messenger_ext_ =
      nullptr;

  DeletionQueue deletion_queue_;
  std::unique_ptr<TransientResourcePool> transient_resource_pool_;

  // Transient UBO+descriptor pool for textured rect draws (double-buffered per FIF)
  struct SliceDrawResource {
    std::shared_ptr<UniformBuffer> ubo;
    std::shared_ptr<DescriptorSet> descriptor;
    VkImageView bound_texture = VK_NULL_HANDLE;
    VkSampler bound_sampler = VK_NULL_HANDLE;
  };

  std::vector<SliceDrawResource> slice_pool_[kMaxFramesInFlight];
  uint32_t slice_pool_used_[kMaxFramesInFlight] = {};
  SliceDrawResource& AcquireSliceResource(
      std::shared_ptr<Texture> texture,
      std::shared_ptr<DescriptorSetLayout> layout);

  // Ray tracing support
  std::shared_ptr<AccelerationStructureManager> as_manager_;
  bool rt_supported_ = false;
  VkPhysicalDeviceRayTracingPipelinePropertiesKHR rt_pipeline_properties_{};
  VkPhysicalDeviceAccelerationStructurePropertiesKHR rt_as_properties_{};
  bool CheckRayTracingSupport(VkPhysicalDevice device);

  // RT function pointers
  PFN_vkCreateAccelerationStructureKHR pfn_vkCreateAccelerationStructureKHR_ =
      nullptr;
  PFN_vkDestroyAccelerationStructureKHR pfn_vkDestroyAccelerationStructureKHR_ =
      nullptr;
  PFN_vkGetAccelerationStructureBuildSizesKHR
      pfn_vkGetAccelerationStructureBuildSizesKHR_ = nullptr;
  PFN_vkCmdBuildAccelerationStructuresKHR
      pfn_vkCmdBuildAccelerationStructuresKHR_ = nullptr;
  PFN_vkGetAccelerationStructureDeviceAddressKHR
      pfn_vkGetAccelerationStructureDeviceAddressKHR_ = nullptr;
  PFN_vkCreateRayTracingPipelinesKHR pfn_vkCreateRayTracingPipelinesKHR_ =
      nullptr;
  PFN_vkGetRayTracingShaderGroupHandlesKHR
      pfn_vkGetRayTracingShaderGroupHandlesKHR_ = nullptr;
  PFN_vkCmdTraceRaysKHR pfn_vkCmdTraceRaysKHR_ = nullptr;
};

#ifdef VULKAN_VALIDATION
static VKAPI_ATTR VkBool32 VKAPI_CALL DebugCallback(
    VkDebugUtilsMessageSeverityFlagBitsEXT message_severity,
    VkDebugUtilsMessageTypeFlagsEXT message_type,
    const VkDebugUtilsMessengerCallbackDataEXT* callback_data, void* user_data);
#endif

}  // namespace wiesel