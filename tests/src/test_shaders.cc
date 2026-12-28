//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

// Engine shaders are compiled at startup, so a broken one only shows when the
// editor is launched. This runs every one through the same compiler headless.

#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>

#include "rendering/w_shader.h"
#include "rendering/w_surface_shader.h"
#include "util/w_spirv.h"
#include "w_test.h"

using namespace wiesel;

namespace {

// Serves #include "name" from the engine's shader directory, by the same
// path rule the engine applies to its own shaders.
bool ReadShaderFile(const std::string& name, std::string& out) {
  std::ifstream file(
      ResolveShaderIncludePath(WIESEL_SHADER_DIR "/shader.frag", name),
      std::ios::binary);
  if (!file) {
    return false;
  }
  out.assign((std::istreambuf_iterator<char>(file)),
             std::istreambuf_iterator<char>());
  return true;
}

bool CompileFragment(const std::string& source, std::string* log = nullptr,
                     const std::vector<std::string>& defines = {}) {
  std::vector<char> text(source.begin(), source.end());
  std::vector<uint32_t> code;
  return spirv::ShaderToSPV(ShaderTypeFragment, false, text, defines, code,
                            ReadShaderFile, log) &&
         !code.empty();
}

// The fragment shaders a material's surface shader is pasted into.
const char* const kMeshFragmentShaders[] = {"geometry_shader.frag",
                                            "transparency_shader.frag"};

}  // namespace

WIESEL_TEST(EngineShadersCompile) {
  const std::map<std::string, ShaderType> stages = {
      {".vert", ShaderTypeVertex},  {".frag", ShaderTypeFragment},
      {".comp", ShaderTypeCompute}, {".rgen", ShaderTypeRayGen},
      {".rmiss", ShaderTypeMiss},   {".rchit", ShaderTypeClosestHit},
      {".rahit", ShaderTypeAnyHit},
  };

  spirv::Init();
  int compiled = 0;
  for (const auto& entry :
       std::filesystem::directory_iterator(WIESEL_SHADER_DIR)) {
    auto stage = stages.find(entry.path().extension().string());
    if (stage == stages.end()) {
      continue;
    }
    std::ifstream file(entry.path(), std::ios::binary);
    std::vector<char> source((std::istreambuf_iterator<char>(file)),
                             std::istreambuf_iterator<char>());
    std::vector<uint32_t> code;
    bool ok = spirv::ShaderToSPV(stage->second, false, source, {}, code,
                                 ReadShaderFile);
    if (!ok || code.empty()) {
      test::Fail(WIESEL_LOCATION, entry.path().filename().string());
    }
    compiled++;
  }
  spirv::Cleanup();

  // The directory moved or the macro is wrong if nothing was found.
  EXPECT_TRUE(compiled > 0);
}

// The features build these with defines, which the plain pass above leaves
// out.
WIESEL_TEST(ShaderVariantsCompile) {
  struct Variant {
    const char* file;
    std::vector<std::string> defines;
  };

  const Variant variants[] = {
      {"lighting_shader.frag", {"USE_IBL"}},
      {"lighting_shader.frag", {"USE_RT_SHADOWS"}},
      {"lighting_shader.frag", {"USE_RT_SHADOWS", "USE_IBL"}},
      {"transparency_shader.frag", {"USE_IBL"}},
      {"reflection_blur.frag", {"BLUR_VERTICAL"}},
      {"reflection_apply.frag", {"USE_IBL"}},
      {"fog_march.frag", {"USE_IBL"}},
      {"fog_blur.frag", {"BLUR_VERTICAL"}},
      {"particle.frag", {"USE_GLOW_TARGET"}},
      {"transparency_shader.frag", {"USE_GLOW_TARGET"}},
      {"transparency_shader.frag", {"USE_IBL", "USE_GLOW_TARGET"}},
  };

  spirv::Init();
  for (const Variant& variant : variants) {
    std::ifstream file(std::string(WIESEL_SHADER_DIR "/") + variant.file,
                       std::ios::binary);
    std::vector<char> source((std::istreambuf_iterator<char>(file)),
                             std::istreambuf_iterator<char>());
    std::vector<uint32_t> code;
    std::string log;
    bool ok = spirv::ShaderToSPV(ShaderTypeFragment, false, source,
                                 variant.defines, code, ReadShaderFile, &log);
    if (!ok || code.empty()) {
      std::string name = variant.file;
      for (const std::string& define : variant.defines) {
        name += " " + define;
      }
      test::Fail(WIESEL_LOCATION, name + ": " + log);
    }
  }
  spirv::Cleanup();
}

WIESEL_TEST(ShaderIncludesAreReadNextToTheShader) {
  EXPECT_TRUE(ResolveShaderIncludePath("engine://shaders/geometry_shader.frag",
                                       "mesh_surface.glsl") ==
              "engine://shaders/mesh_surface.glsl");
  // A name with a mount point is taken as it is.
  EXPECT_TRUE(ResolveShaderIncludePath("engine://shaders/a.frag",
                                       "app://shaders/common.glsl") ==
              "app://shaders/common.glsl");
  EXPECT_TRUE(ResolveShaderIncludePath("a.frag", "b.glsl") == "b.glsl");
}

// A warning ring that pulses outward: the kind of effect the hook is for.
WIESEL_TEST(SurfaceShaderCompilesIntoMeshShaders) {
  const std::string surface =
      "void surface(inout Surface s, in SurfaceInput i) {\n"
      "    float ring = abs(sin(length(i.worldPos.xz) * 4.0 - i.time * 3.0));\n"
      "    s.albedo = mix(s.albedo, i.params.rgb, ring * i.params.a);\n"
      "    s.emissive = ring;\n"
      "}\n";

  spirv::Init();
  for (const char* name : kMeshFragmentShaders) {
    std::string source;
    EXPECT_TRUE(ReadShaderFile(name, source));
    std::string spliced = SpliceSurfaceShader(source, surface);
    EXPECT_TRUE(spliced != source);
    EXPECT_TRUE(spliced.find("#define WIESEL_SURFACE") != std::string::npos);
    std::string log;
    if (!CompileFragment(spliced, &log)) {
      test::Fail(WIESEL_LOCATION, std::string(name) + ": " + log);
    }
  }
  spirv::Cleanup();
}

// A surface shader asks for bloom the same way in both mesh passes, and the
// transparency pass compiles it for its glow target too.
WIESEL_TEST(SurfaceShaderGlowCompilesIntoMeshShaders) {
  const std::string surface =
      "void surface(inout Surface s, in SurfaceInput i) {\n"
      "    s.glow = i.params.a;\n"
      "}\n";

  spirv::Init();
  for (const char* name : kMeshFragmentShaders) {
    std::string source;
    EXPECT_TRUE(ReadShaderFile(name, source));
    std::string log;
    if (!CompileFragment(SpliceSurfaceShader(source, surface), &log)) {
      test::Fail(WIESEL_LOCATION, std::string(name) + ": " + log);
    }
  }
  std::string source;
  EXPECT_TRUE(ReadShaderFile("transparency_shader.frag", source));
  std::string spliced = SpliceSurfaceShader(source, surface);
  const std::vector<std::string> variants[] = {{"USE_GLOW_TARGET"},
                                               {"USE_IBL", "USE_GLOW_TARGET"}};
  for (const std::vector<std::string>& defines : variants) {
    std::string log;
    if (!CompileFragment(spliced, &log, defines)) {
      test::Fail(WIESEL_LOCATION, "transparency glow target: " + log);
    }
  }
  spirv::Cleanup();
}

// A project's typo must come back as a message about the project's file.
// The pass then keeps drawing with the engine's own shader.
WIESEL_TEST(BrokenSurfaceShaderReportsItsOwnLine) {
  const std::string surface =
      "void surface(inout Surface s, in SurfaceInput i) {\n"
      "    s.albedo = vec3(1.0);\n"
      "    s.nothing = 2.0;\n"
      "}\n";

  spirv::Init();
  for (const char* name : kMeshFragmentShaders) {
    std::string source;
    EXPECT_TRUE(ReadShaderFile(name, source));
    std::string log;
    EXPECT_TRUE(!CompileFragment(SpliceSurfaceShader(source, surface), &log));
    // Source string 1 is the asset, and the mistake is on its third line.
    if (log.find("1:3:") == std::string::npos) {
      test::Fail(WIESEL_LOCATION, std::string(name) + ": " + log);
    }
  }
  spirv::Cleanup();
}

// After the pasted code the template's own line numbers have to be back, or
// an engine side error would point at the wrong place.
WIESEL_TEST(SpliceKeepsTemplateLineNumbers) {
  std::string spliced = SpliceSurfaceShader("a\nb\n//@surface\nd\n", "x\ny");
  EXPECT_TRUE(
      spliced ==
      "a\nb\n#define WIESEL_SURFACE 1\n#line 1 1\nx\ny\n#line 4 0\nd\n");

  // No marker, nothing to paste into.
  EXPECT_TRUE(SpliceSurfaceShader("a\nb\n", "x") == "a\nb\n");
}

WIESEL_TEST(ShadersAreCompiledAgainOnlyWhenTheyChange) {
  const std::string source =
      "#version 460\n"
      "#extension GL_GOOGLE_include_directive : require\n"
      "#include \"shade.glsl\"\n"
      "layout(location = 0) out vec4 color;\n"
      "void main() { color = vec4(SHADE); }\n";
  const std::vector<char> text(source.begin(), source.end());
  // The cache reads an include once to compare it, the compiler once more.
  int reads = 0;
  std::string shade = "#define SHADE 0.25\n";
  spirv::IncludeResolver include = [&](const std::string& name,
                                       std::string& out) {
    reads++;
    out = shade;
    return name == "shade.glsl";
  };
  spirv::Init();
  spirv::CodeCache cache;
  std::vector<uint32_t> first;
  std::vector<uint32_t> second;
  EXPECT_TRUE(cache.Compile("a", ShaderTypeFragment, false, text, {}, first,
                            include));
  EXPECT_TRUE(reads == 1);
  EXPECT_TRUE(cache.Compile("a", ShaderTypeFragment, false, text, {}, second,
                            include));
  EXPECT_TRUE(reads == 2);
  EXPECT_TRUE(!first.empty() && first == second);

  shade = "#define SHADE 0.75\n";
  EXPECT_TRUE(cache.Compile("a", ShaderTypeFragment, false, text, {}, second,
                            include));
  EXPECT_TRUE(reads == 4);
  EXPECT_TRUE(first != second);

  // Other defines are another shader, and a broken one is not remembered.
  EXPECT_TRUE(cache.Compile("a", ShaderTypeFragment, false, text, {"OTHER"},
                            second, include));
  EXPECT_TRUE(reads == 5);
  shade = "";
  std::string log;
  EXPECT_TRUE(!cache.Compile("a", ShaderTypeFragment, false, text, {}, second,
                             include, &log));
  EXPECT_TRUE(!log.empty());
  spirv::Cleanup();
}
