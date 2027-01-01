<div align="center">

<img src=".github/logo.png" alt="Wiesel" width="160">

# Wiesel Engine

**A cross-platform C++ game engine with a Vulkan renderer, C# scripting, and an editor.**

</div>

![Editor](.github/project.png)

The [build workflow](.github/workflows/build-release.yml) covers Windows, Linux, and macOS. Games can also be built for [iPhones and iPads](#ios), which is experimental.

Wiesel is in active development. APIs and file formats change, and `TOCHECK` comments in the code mark what still has to be tried on a graphics card, in the editor, or on a phone.

## Features

- **Vulkan renderer** - deferred PBR on a render graph with dynamic rendering (Vulkan 1.4): cascaded and **ray-traced shadows**, clustered point lights, SSAO, image-based lighting, screen space reflections, volumetric fog, bloom, motion blur, toon shading, HDR tone mapping, and MSAA, TAA, or FXAA
- **Meshes and materials** - surface shaders in GLSL, instancing, generated levels of detail, render scale, and quality presets
- **Particles** - effects with collisions, sub-emitters, trails, meshes, and lights, plus line renderers
- **Animation** - controllers with layers, bone masks, blended motions, and constraints for aiming, reaching, feet on the ground, and cloth. Skeletons can share clips, and clips can also drive component properties and sprites
- **C# scripting** - Mono with hot-reload, lifecycle, physics, and input callbacks, and typed access to assets
- **Editor** - scene hierarchy, inspector, asset browser, prefabs, gizmos, play/stop with snapshot restore, undo/redo, command palette, dockable panels, render and GPU memory stats, and editors for particle effects, animation clips, and animation controllers
- **Code editor** - syntax highlighting for C#, RML, and RCSS, and autocomplete, diagnostics, semantic highlighting, and hover for C# from a language server
- **Physics** - Jolt with box, sphere, capsule, and mesh colliders, constraints, a character controller, triggers, one-way platforms, raycasts, and overlap queries
- **Networking** - replication from server to clients with ownership, snapshot interpolation, network variables, and RPCs
- **Matchmaking** - matches and lobbies for peer-to-peer games through a [zmustr](vendor/zmustr) server, which the editor exports ready to run with Docker
- **UI** - [RmlUi](https://github.com/mikke89/RmlUi) documents on canvases on the screen or in the world, with data binding, hot-reload, and gamepad navigation
- **Audio** - 3D sound, pitch and pan per voice, music, volume buses, a limiter, and reverb zones
- **2D** - sprites with atlas support, orthographic camera, 9-slice images, and custom cursors
- **Input** - data-driven contexts for keyboard, mouse, and gamepads, touch, rumble, and up to four local players with split screen
- **Assets** - virtual file system over folders and `.wpak` archives, async loading, stable `.meta` handles, and a cache of baked textures (BC7) and models
- **Export** - standalone games with compressed archives and scripts as machine code
- **Debugging** - console and profiler over the running game (F7 and F6), Tracy, crash reports, and runs without a window
- **ECS** - EnTT with priority-ordered systems and generated reflection code

## Building

### Requirements

- C++23 compiler. The workflow uses MSVC, GCC 14, and Apple Clang
- CMake 3.26+ and Ninja
- Vulkan SDK 1.4
- Mono with its development files. On Windows `MONO_ROOT` has to point to it, elsewhere `pkg-config` has to find `mono-2`
- .NET SDK, which compiles the scripts. The workflow uses 8.0
- OpenSSL

The [build workflow](.github/workflows/build-release.yml) shows how to install most of them on each system. The engine needs a graphics driver with Vulkan 1.4, and on x86-64 a processor with AVX2. Ray-traced shadows are only there when the graphics card supports them.

### Build

```bash
git clone https://github.com/irrld/wiesel.git
cd wiesel
# The submodules have SSH addresses. This reads them over HTTPS, without a key.
git -c url.https://github.com/.insteadOf=git@github.com: submodule update --init --recursive

cmake --preset release -DENABLE_OPT=OFF
cmake --build --preset release --target bundle-editor
```

`ENABLE_OPT=OFF` leaves SPIRV-Tools out of glslang, whose repository does not have them. The first configure downloads SDL3, Tracy, and nlohmann/json.

`build/release/bundle` then has the editor and the runtime with their assets and Mono. Start them from inside that folder, which is also where they compile scripts to:

```bash
cd build/release/bundle
./wiesel-editor
```

### Working on the engine

The `debug` preset turns on Tracy and the Vulkan validation layers, `release-tracy` does the same for an optimized build. Without a bundle, the programs have to be told where the assets are:

```bash
cmake --preset debug -DENABLE_OPT=OFF
cmake --build --preset debug
cd build/debug/editor
./wiesel-editor --engine-assets ../../../wiesel/assets --editor-assets ../../../editor/assets
```

[`CLAUDE.md`](CLAUDE.md) describes the architecture and the coding style. `doxygen docs/Doxyfile` writes the reference of the C++ and C# APIs to `docs/html`.

The tests need neither a window nor a graphics card, and also compile the shaders of the engine. From the root of the repository:

```bash
build/debug/tests/wiesel-tests            # all of them
build/debug/tests/wiesel-tests Particle   # those with this in their name
```

[`tests/matchmaking.sh`](tests/matchmaking.sh) runs the ones that need a matchmaking server.

## Making a Game

<p align="center"><img src=".github/welcome.png" alt="Project launcher" width="720"></p>

The quickest way in is the [sample projects](https://github.com/teoncreative/wiesel-samples), of which `coin_run` is a small complete game. To start from nothing, **New Project** makes one in the folder you choose: a `.wiesel` file for the editor, `gameinfo.wgame` with the settings of the game, and `assets/`.

Scripts are made in the asset browser and added to an entity with **Add Component > Script**. Public fields show up in the inspector:

```csharp
using WieselEngine;

public class Spinner : MonoBehavior
{
    public float Speed = 90.0f;

    private TransformComponent transform;

    public override void OnStart()
    {
        transform = GetComponent<TransformComponent>();
    }

    public override void OnUpdate(float deltaTime)
    {
        transform.Rotation += new Vector3f(0.0f, Speed * deltaTime, 0.0f);
    }
}
```

Autocomplete needs a language server. **Edit > Editor Settings** installs `csharp-ls` or takes the command of another one.

### Running and exporting

`wiesel-runtime` plays, tests, and exports a project without the editor. From the folder of the bundle:

```bash
./wiesel-runtime --game-info GAME/gameinfo.wgame --app-assets GAME/assets
./wiesel-runtime --game-info GAME/gameinfo.wgame --app-assets GAME/assets --export OUT
```

**File > Export Game** in the editor is the same export. What matters most:

- Scripts become machine code without names. That takes `clang`, a game for Windows also `lld-link`, and Wine on other systems. `--export-plain-scripts` exports them readable instead, which is the only way on macOS so far.
- `--export-runtime DIR` exports for another system, with the editor bundle of that system in `DIR`.
- `--headless --frames N --fixed-delta DT` runs a game without a window, for example to test scripts.

All options are in [`w_engine_options.cc`](wiesel/src/w_engine_options.cc) and in `--help`.

### iOS

Experimental. On a Mac with Xcode, and the tools that [`build_deps.sh`](tools/ios/build_deps.sh) names. Export the game first, on any computer:

```bash
wiesel-runtime --export game --export-platform mobile --app-assets ... --game-info ...
```

That also makes textures, models, and sounds smaller. `platforms` in `gameinfo.wgame` sets how much, see [`w_platform_profile.h`](wiesel/include/game/w_platform_profile.h). Then build the libraries once and the app:

```bash
tools/ios/build_deps.sh build/ios-deps
cmake -S . -B build/ios -G Ninja --toolchain cmake/ios.cmake -DENABLE_OPT=OFF \
  -DWIESEL_IOS_DEPS=$PWD/build/ios-deps -DWIESEL_GAME=$PWD/game \
  -DWIESEL_APP_NAME=MyGame -DWIESEL_APP_ID=com.example.mygame -DWIESEL_APP_ICON=$PWD/icon.png
cmake --build build/ios --target wiesel-archive
```

`-DWIESEL_APP_TEST=ON` is for testers: the Files app shows what the game writes, with its log. `build/ios/App.xcarchive` is unsigned. The simulator cannot draw the renderer.

## Project Structure

```
wiesel/     Engine library (headers, source, shaders, C# scripts)
editor/     Editor application
runtime/    wiesel-runtime for development and wiesel-player, which games ship with
libs/       Internal libraries (wpak, monolib)
tools/      Asset packer, reflection generator, script protection, iOS libraries
tests/      Tests without a window, and a small game to test matchmaking
cmake/      Scripts and toolchains of the build
docs/       Doxygen configuration
vendor/     Third-party dependencies (git submodules)
```

## Roadmap

Planned, with more detail in [`TODO`](TODO) for some of it:

- Reflection probes and planar reflections
- Dithered crossfade between levels of detail
- Occlusion culling (HZB)
- Depth of field
- Upscaling (DLSS / FSR / XeSS)
- Level streaming / world partition
- Visual node-based shader editor
- Coroutines and debug drawing for C# scripts
- Exported dedicated servers
- Runtime for the web

## A Note from the Author

I started this project back in March 2023. At the time I had no idea how Vulkan worked and simply wanted to learn, so I began building Wiesel without any expectation that it would get this far. Looking back, I can safely say that most of my early decisions held up well, and I'm genuinely happy with how the overall structure of the renderer and the rest of the engine turned out. Of course, I've learned a lot more about C++ and programming in general since then, so I'm confident there's still plenty of room to improve.

My goal is to get Wiesel to a state that is stable and ready for building actual, high-quality games. I may not always work on it full time, but feel free to tinker around and open pull requests. I'm always thrilled to see people contribute to something I've built.

## Third-Party Libraries

[Vulkan](https://www.vulkan.org/),
[Jolt Physics](https://github.com/jrouwe/JoltPhysics),
[SDL3](https://www.libsdl.org/),
[Dear ImGui](https://github.com/ocornut/imgui),
[ImGuizmo](https://github.com/CedricGuillemet/ImGuizmo),
[imnodes](https://github.com/Nelarius/imnodes),
[ImGuiColorTextEdit](https://github.com/teoncreative/ImGuiColorTextEdit),
[RmlUi](https://github.com/mikke89/RmlUi),
[EnTT](https://github.com/skypjack/entt),
[GLM](https://github.com/g-truc/glm),
[Assimp](https://github.com/assimp/assimp),
[meshoptimizer](https://github.com/zeux/meshoptimizer),
[bc7enc_rdo](https://github.com/richgel999/bc7enc_rdo),
[stb](https://github.com/nothings/stb),
[FreeType](https://freetype.org/),
[miniaudio](https://miniaud.io/),
[glslang](https://github.com/KhronosGroup/glslang),
[VMA](https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator),
[Mono](https://www.mono-project.com/),
[znet](https://github.com/teoncreative/znet),
[zmustr](https://github.com/teoncreative/zmustr),
[urkern](https://github.com/teoncreative/urkern),
[OpenSSL](https://www.openssl.org/),
[Zstandard](https://github.com/facebook/zstd),
[nlohmann/json](https://github.com/nlohmann/json),
[RapidJSON](https://github.com/Tencent/rapidjson),
[cxxopts](https://github.com/jarro2783/cxxopts),
[efsw](https://github.com/SpartanJ/efsw),
[Native File Dialog Extended](https://github.com/btzy/nativefiledialog-extended),
[discord-rpc](https://github.com/discord/discord-rpc),
[Tracy](https://github.com/wolfpld/tracy)

## License

[Apache License 2.0](LICENSE)
