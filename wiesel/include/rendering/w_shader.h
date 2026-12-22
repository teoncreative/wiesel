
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

namespace wiesel {

// Where `#include "name"` in the shader at `shader_path` is read from: next
// to the shader itself, or `name` as it is when it carries a mount point
// ("app://...").
std::string ResolveShaderIncludePath(const std::string& shader_path,
                                     const std::string& name);
enum ShaderType {
  ShaderTypeVertex,
  ShaderTypeFragment,
  ShaderTypeRayGen,
  ShaderTypeClosestHit,
  ShaderTypeMiss,
  ShaderTypeAnyHit,
  ShaderTypeIntersection,
  ShaderTypeCallable,
  ShaderTypeCompute
};

enum ShaderSource { ShaderSourcePrecompiled, ShaderSourceSource };

enum ShaderLang { ShaderLangGLSL, ShaderLangHLSL };

VkShaderStageFlagBits GetShaderFlagBitsByType(ShaderType type);

struct ShaderProperties {
  ShaderType type;
  ShaderLang lang;
  std::string main;
  ShaderSource source;
  std::string virtual_path;
  std::vector<std::string> defines;
  // GLSL to compile instead of the file at virtual_path. The path then only
  // names the shader in logs and anchors its #include lines.
  std::string source_text;
};

struct Shader {
  // Throws when the shader does not compile. Engine shaders use this: a
  // broken one is a bug to fix, not a state to run in.
  Shader(ShaderProperties properties);
  ~Shader();

  // For shaders the engine did not write. Returns null and fills `log` with
  // the compiler's messages when the source does not compile.
  static std::shared_ptr<Shader> TryCreate(ShaderProperties properties,
                                           std::string* log);

  VkShaderModule shader_module_;
  ShaderProperties properties_;

 private:
  Shader(ShaderProperties properties, const std::vector<uint32_t>& code);
  void CreateModule(const std::vector<uint32_t>& code);
};

}  // namespace wiesel