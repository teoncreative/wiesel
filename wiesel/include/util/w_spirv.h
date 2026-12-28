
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
#include <SPIRV/GlslangToSpv.h>
#include <functional>
#include <mutex>
#include <string>
#include <unordered_map>
#include "glslang/Include/ResourceLimits.h"
#include "glslang/Public/ShaderLang.h"
#include "rendering/w_shader.h"

namespace wiesel::spirv {
void Init();
void Cleanup();
void InitResources(TBuiltInResource& resources);
EShLanguage FindLanguage(ShaderType type);
// Supplies the text of a file named by #include "name". Returns false when
// there is no such file.
using IncludeResolver =
    std::function<bool(const std::string& name, std::string& out)>;

// Compiles GLSL to SPIR-V. Without a resolver an #include is an error. On
// failure the compiler's messages go to `log` when given, to stdout otherwise.
bool ShaderToSPV(ShaderType type, bool debug, const std::vector<char>& input,
                 const std::vector<std::string>& defines,
                 std::vector<uint32_t>& output,
                 const IncludeResolver& include = nullptr,
                 std::string* log = nullptr);

// Remembers what shaders compiled to. Flipping a render option builds most
// pipelines again, from sources that have not changed.
class CodeCache {
 public:
  // As ShaderToSPV. Compiles only when the source, the defines or a file it
  // includes differ from last time. `path` tells apart shaders that resolve
  // the same include to different files.
  bool Compile(const std::string& path, ShaderType type, bool debug,
               const std::vector<char>& input,
               const std::vector<std::string>& defines,
               std::vector<uint32_t>& output, const IncludeResolver& include,
               std::string* log = nullptr);

 private:
  struct Entry {
    std::unordered_map<std::string, std::string> includes;
    std::vector<uint32_t> code;
  };

  std::mutex mutex_;
  std::unordered_map<std::string, Entry> entries_;
};
}  // namespace wiesel::spirv
