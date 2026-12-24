# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Build Commands

The project uses CMake with Ninja and C++23. Build presets are defined in `CMakePresets.json`.

```bash
# Configure
cmake --preset debug    # Debug build (Tracy, Vulkan validation, GPU profiling)
cmake --preset release  # Release build

# Build
cmake --build --preset debug
cmake --build --preset release

# Build specific targets
cmake --build --preset debug --target wiesel-editor
cmake --build --preset debug --target wiesel-runtime
cmake --build --preset debug --target assetpacker

# Create editor bundle (packs assets, compiles scripts, copies runtime + mono)
cmake --build --preset debug --target bundle-editor
```

`wiesel-tests` (`tests/src`) is a headless suite for everything that needs no GPU: `cmake --build --preset debug --target wiesel-tests`, then `build/debug/tests/wiesel-tests`. It also compiles every engine shader. Rendering itself is checked by hand in the editor and runtime. Scripts can be exercised without a window through `wiesel-runtime --headless --frames N --fixed-delta DT --game-info ... --app-assets ... --engine-assets wiesel/assets`. Add `--game-data DIR` so a test run keeps its `user://` files out of the player's. Headless there is no renderer, window or cursor: asset loaders stop at the CPU side (a model keeps its meshes, nodes and clips, a texture its size), and code a headless frame can reach has to check `Engine::renderer()` before using it.

## Coding Style

- **C++**: Google naming - `snake_case` for variables/functions, `CamelCase` for types, `kConstantName` for constants, `member_name_` for class members
- **C#**: Standard C# conventions - `PascalCase` for methods/properties, `camelCase` for locals
- **GLSL**: `camelCase` for variables
- Never put multiple statements on one line - each statement gets its own line
- Always use braces for if/else/for/while bodies, even single statements
- Never use em dashes (-) in comments or code - use regular hyphens
- Only use `auto` when the type is obvious from the right-hand side (e.g. `auto& tc = entity.GetComponent<TransformComponent>()`)
- Don't use numbered step comments (e.g. `// 1. Do X`, `// 2. Do Y`)
- Logging macros: `LOG_DEBUG`, `LOG_INFO`, `LOG_WARN`, `LOG_ERROR` (no LOG_TRACE)

## Architecture

Wiesel is a C++ game engine with Vulkan rendering, Jolt Physics, and C# scripting via Mono. Left-handed coordinate system (+Z forward). All engine code is in the `Wiesel` namespace.

### Project Layout

- `wiesel/` - Static engine library (core systems, shaders, C# runtime scripts)
- `editor/` - Editor executable (ImGui-based, split into ~8 source files by concern)
- `runtime/` - Standalone game runtime executable
- `libs/monolib/` - Mono C# runtime wrapper library
- `libs/wpak/` - Binary archive format library
- `tools/codegen/` - Reflection code generator (scans WCLASS/WPROPERTY macros)
- `tools/asset_packer/` - Asset packing tool
- `vendor/` - Third-party dependencies (git submodules)

### Engine Singleton

`Engine` is a static singleton (`w_engine.h`) that owns all subsystems: Renderer, VFS, AssetManager, ScriptManager, SceneManager, InputManager, AudioManager, UIManager, ThreadPool, etc. Access via `Engine::renderer()`, `Engine::asset_manager()`, etc.

### Rendering Pipeline

Deferred rendering with a render graph (`w_rendergraph.h`). Render features (`w_render_feature.h`) are pluggable components that register passes on the graph:

Geometry -> SSAO -> Lighting -> IBL -> Transparency -> Particles -> Composite -> Toon (optional) -> TAA -> Bloom -> Motion Blur -> Tone Map -> FXAA -> Canvas/Sprites -> Debug

Each feature implements `SetupResources()` and `AddPasses()`. Features register outputs by well-known string names (e.g. "GBuffer", "Lighting", "PipelineOutput") that downstream features look up via `RenderResourceRegistry`.

Ray traced shadows trace a TLAS that `AccelerationStructureManager` rebuilds every frame. Static meshes share one BLAS per mesh; a skinned mesh gets its own, posed on the GPU by `skin_positions.comp` and refit per frame.

A pass that tests against the G-buffer's depth draws at its sample count. A color target always comes with its resolve, which is what later passes and descriptors read and without MSAA is the target itself: `SetupColorTarget` and `SetupColorLayer` (`w_render_feature.h`) create the pair in a camera's pool, and a pass declares it as an `RGColorTarget` (`RenderGraph::ImportColor`, `DeclareTransientColor`). No feature creates a resolve texture by hand.

Per-camera resources are managed by `CameraResourcePool` (`w_camera.h`). Resource staleness is tracked via `pipeline_version_` on SceneManager - cameras detect version mismatches and rebuild their render graphs.

### ECS

Built on EnTT. Scenes own an `entt::registry`. Components are defined in `w_components.h`. `ComponentRegistry` (`scene/w_component_registry.h`) is the one description of each component type: has, add, remove, and its saved form. A component is registered once in `w_component_serializer.cc` with its save and load code; scene files, prefabs, the editor, script lookups and undo all go through that entry, and its reflected fields hang off it (`ComponentType::Reflection()`). `ComponentRegistry::Restore` rebuilds a component from a saved form the way loading does. Components that point at another entity by handle are listed in `scene/w_entity_links.h`. Systems implement `ISystem` interface (`w_system.h`) and are priority-ordered. 13 built-in systems are registered in `Scene::RegisterSystems()`.

A transform holds its rotation as Euler angles in degrees: yaw around Y, then pitch, then roll around the entity's own forward (`Ry * Rx * Rz`). Convert only through `math::EulerToQuat`, `EulerToMatrix`, `QuatToEuler` and `MatrixToEuler` (`math/w_math.h`); GLM's own Euler functions and ImGuizmo's decomposition use other orders.

### Reflection

`WCLASS()` and `WPROPERTY(Serializable, Animatable, ReadOnly)` macros in headers are no-ops at compile time. `tools/codegen` scans them and generates `entt::meta` registration code.

### Asset System

- VFS (`w_vfs.h`) with mount points: `app://`, `engine://`, `editor://`. Supports physical dirs and `.pak` archives.
- `user://` is the running game's writable directory, mounted by `Engine::SetGameInfo` under the per-user data folder by the game's name, so the editor and a built game share it. It is the only place a script can write (`VirtualFileSystem::WriteUserFile`).
- `AssetManager` handles async loading via ThreadPool, dependency tracking, and version-based reloads.
- JSON asset types register `Serialize`/`Deserialize` with `AssetRegistry` (in `w_asset_registry.cc`), not manual parsing.
- `.meta` sidecar files provide stable UUID handles for assets.

### Particles

CPU particles in `wiesel/include/particles/`. An effect is a `.wparticle` asset (`ParticleEffectData`, plain settings in modules); `ParticleEmitter` simulates one effect in a flat buffer and owns no GPU state, so `tests/src/test_particles.cc` drives it headless. `ParticleEmitterComponent` references an effect, `ParticleSystem` simulates the emitters of a scene plus a pool of entity-less ones behind `Particles.PlayAt`/`EmitAt`, and `ParticleFeature` draws them all. Shapes emit along +Y. Effects in `Mesh` render mode are the exception: `ParticleSystem::GetMeshBatches` hands their particles to the geometry, transparency, shadow and ray tracing passes as mesh instances. `LineRendererComponent` (`w_line_renderer.h`) is a ribbon through script-moved points; it and particle trails are built by `AppendRibbon` and drawn by `ParticleFeature`. `TrailSet` (`w_trail.h`, owned by `ParticleSystem`) holds trails a script feeds through a handle, for things without an entity of their own; they take their look from an effect's trail settings. Outside play mode the system does not run: the editor simulates the selected emitters through `ParticleSystem::UpdatePreview`.

### Skeletal Animation

An `AnimationController` (`.wanimcontroller`, `animation/w_animation_controller.h`) has parameters, layers from the bottom up, and constraints. Every layer is a state machine with a bone mask and a weight; a state plays one clip or a blend of clips by one or two parameters. `AnimationPlayer` runs it and knows neither engine nor renderer, so `tests/src/test_animation.cc` drives it headless. `Evaluate` makes one `LocalPose` (`w_pose.h`), each node inside its parent; blend there, never with matrices in model space, or limbs change their length. A layer in model space keeps its bones turned as in the motion over whatever moves below it, which is how arms aim over running legs.

Only the new state plays during a transition. `PoseTransition` fades out the distance to where the rig was, so transitions can be cut short at any time. A clip remembers how the model it came with stood at rest (`AnimationChannel::rest`), and `BindClip` carries it over to a model with other proportions, bone axes or name prefixes. Both rest poses have to be the same stance, such as a T-pose.

`AnimationSystem` advances the players, then `SkeletalAnimRuntime::FinishPose` turns the animated pose into the final one: rotations of scripts (`bone_overrides`), then the constraints of the controller (`w_rig_constraints.h`: turn bones by a parameter, reach a target with a hand or foot, keep feet on the ground), then targets of scripts. It also updates the bounds used for culling. Entities with a `BoneAttachmentComponent` are placed last, so what hangs on a hand is not a frame late.

A rig plays the model its skinned meshes draw: `SkinnedMeshSystem` puts it on that model with `SkeletalAnimRuntime::SetModel`, again when the meshes get another model or the model is reloaded, and that starts the runtime over, since everything in it is indexed by the model's nodes. A controller asset is never changed in place: players notice a new one by its pointer, so the editor stores a new copy for every change.

### Scene Management

`Scene::LinkEntities` and `UnlinkEntities` keep an entity where it is in the world: they read `Scene::GetWorldMatrix`, which is built from the transforms as they are and not from the matrix a `TransformComponent` caches until the next transform update, and write the new local transform with `SetWorldMatrix`. Never add or subtract rotation angles to move between spaces.

Entities reference each other by UUID (constraint targets, skeleton roots, script entity fields). An entity tree is deserialized with `EntityIds::Keep` (scene load, undo) or `EntityIds::Fresh` (prefab instances, paste, duplicate), which gives every entity a new id and rewrites references inside the tree.

`SceneManager` supports additive scene loading (`LoadSceneMode::Single`/`Additive`), async loading, and loading screens. A script can load and unload scenes in the middle of a frame. `SceneManager::OnUpdate`, `OnEvent` and `EndFrame` reach the scenes through `WalkLoadedScenes`, which holds nothing across a scene's turn; code that runs scripts per scene goes through those and does not loop over `GetLoadedScenes()` itself. `UnloadScene` is queued and takes the scene out at the next `BeginFrame`; the synchronous loads change the list at once. `MultiScene` wrapper enables cross-scene entity iteration and multi-camera rendering. Entity IDs pack an 8-bit scene index + 24-bit entity ID for the pick buffer.

### C# Scripting

Mono runtime managed by `ScriptManager`. C# classes extend `MonoBehavior` with lifecycle callbacks (OnStart, OnUpdate, OnLateUpdate, OnDisable, OnDestroy, collision/trigger/input callbacks). Scripts run before transforms and animation settle, so OnUpdate sees last frame's bone and socket poses; OnLateUpdate (`LateBehaviorSystem`) runs after animation and what it moves is settled again before rendering. Scripts hot-reload in the editor. Compilation uses `dotnet build` (Roslyn), runtime is Mono.

### Matchmaking

`MatchmakingManager` (`Engine::matchmaking()`, `networking/w_matchmaking_manager.h`) is online play for games that connect their players to each other: `MatchmakingClient` keeps the connection to a zmustr service, `PeerMesh` the direct or relayed connections, both on threads of their own that only fill queues. Everything else happens in `Update`, once per frame. Scripts use `Matchmaking.cs`: events arrive in `MonoBehavior.OnMatchmaking`, messages wait for `Matchmaking.Receive`. It has nothing to do with `NetworkManager`, which is server and client with replication.

Which server and which queues a game has is `GameInfo::matchmaking` (`networking/w_matchmaking_settings.h`), edited under Online in Project Settings, in the JSON the service itself reads. `ExportMatchmakingServer` (`w_matchmaking_export.h`) writes a folder that runs the service with Docker, out of `vendor/zmustr`. Instructions for the server are in `vendor/zmustr/deploy/README.md` and go into the export.

`tests/matchmaking.sh ZMUSTR build/debug/tests/wiesel-tests build/debug/runtime/wiesel-runtime` tests it against a real service, the last one by playing the game in `tests/matchmaking` with two runtimes. Without the script those tests pass without doing anything.

### Shader Conventions

- Geometry vertex shader outputs world-space normals
- G-buffer normals encoded as `normal * 0.5 + 0.5` (UNORM), decoded as `rgb * 2.0 - 1.0`
- Depth buffer stores positive linear depth
- The scene is drawn in linear light (`kSceneColorFormat`, 16 bit float) until `ToneMapFeature` turns it into the sRGB colors of the screen, scaled by `RendererOptions::exposure`. Passes before it write linear light, passes after it screen colors. Every color somebody picks (tints, lights, ambient, clear color, particles, sprites) is sRGB and converted once where it enters the renderer: `SrgbToLinear` (`util/w_color.h`) or `toLinear` (`color_space.glsl`, available in surface shaders, whose `Surface.albedo` is linear)
- Color/albedo textures use `VK_FORMAT_R8G8B8A8_SRGB`; normal maps and data textures must use `VK_FORMAT_R8G8B8A8_UNORM`
- SSAO transforms world-space normals to view space with `mat3(cam.viewMatrix) * worldNormal`
- Which texture slots a mesh samples comes per instance (`InstanceData.materialFlags`, from `Material::GetTextureFlags()`), and `Material::IsTransparent()` picks the pass, so both follow the material a renderer draws with
- A material can name a surface shader (`.wshader`, `Material::surface_shader`): a `surface()` function pasted into `geometry_shader.frag` and `transparency_shader.frag` at their `//@surface` line. `mesh_surface.glsl` defines what it reads and writes, `SurfacePipelineSet` builds one pipeline per shader, and a shader that does not compile falls back to the engine's own
- Shaders may `#include "file.glsl"` from the shader directory (needs `#extension GL_GOOGLE_include_directive : require`)
- A frame's light list holds `MAX_LIGHTS` directional and as many point lights (`LightGatherer`, `scene/w_lights.h`). Past that the point lights nearest the camera are kept and the rest reported once. Directional lights that cast shadows (`LightDirect::cast_shadows`) come first, oldest first; the first of them is the sun and alone gets the cascades, the others only add light. Ray traced shadows trace the same list in the same order. `LightDirect`, `LightPoint` and the camera block are declared by hand in each shader that reads them, so a layout change has to be made in all of them
- Skinned meshes are bent by `skinMatrix()` (`skinning.glsl`), which blends rotations as dual quaternions so joints keep their volume. Every pass that draws or traces a skinned mesh goes through it, or the poses drift apart
- A view direction comes from `viewDirection()` (`view_direction.glsl`), not from the camera position, which means nothing for an orthographic camera
- Normals are carried by `InstanceData.normalMatrix`, the inverse transpose of the model matrix (`math::NormalMatrix`), never by the model matrix itself
- Bloom picks pixels by brightness, or with `RendererOptions::bloom_selective` only what asks for it. A surface shader sets `Surface.glow`; particle effects (`ParticleRendererModule::glow`, also for their trails and script trails) and line renderers (`LineRendererComponent::glow`) ask by a setting. Opaque meshes keep their glow in the alpha of the normal buffer. The transparency and particle passes write a second target each ("TransparencyGlow", "ParticleGlow"), only while `RendererOptions::SelectiveBloom()` holds, through their fragment shaders compiled with `USE_GLOW_TARGET`
- std140: never use `float arr[N]` (element stride rounds to vec4). `GLM_FORCE_DEFAULT_ALIGNED_GENTYPES` is enabled so `glm::mat3` = 48 bytes, matching std140 layout

### Multi-Frame-in-Flight

2 frames in flight. `DeletionQueue` (`w_deletion_queue.h`) defers Vulkan resource destruction by N frames. Cross-frame `render_order_semaphores_` serialize GPU execution for shared render targets.

Texture and model loads upload from worker threads, each with its own command pool (`Renderer::SetThreadCommandPool`). Every queue call holds the renderer's queue lock. Wait for the device with `Renderer::WaitDeviceIdle`, never `vkDeviceWaitIdle`, and wrap third-party code that uses the queue in `Renderer::LockQueues`.

### Editor

Editor is `EditorLayer` pushed onto the Application layer stack. Split into 8 files: core, viewport, hierarchy, inspector, panels, menus, project, code. Uses ImGui with FreeType font rendering. Undo/redo via `CommandStack` with `IEditorCommand` pattern. A command names its entity by scene and id (`EntityTarget`), never by handle or `Entity`, since undoing a delete recreates the entity under a new handle. Inspector edits need no undo code: `ObserveComponent` compares a component's saved form before and after its widgets run and records a `ComponentCommand`, which also covers adding and removing it. A field is undoable exactly when it is saved. `tests/src/test_undo.cc` drives the commands headless and compares the saved scene at every step.