
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "util/w_spirv.h"

#include <algorithm>

#include "glslang/Public/ResourceLimits.h"
#include "util/w_logger.h"

namespace wiesel::spirv {

void Init() {
  LOG_DEBUG("Initializing glslang");
  glslang::InitializeProcess();
}

void Cleanup() {
  LOG_DEBUG("Cleaning up glslang");
  glslang::FinalizeProcess();
}

void InitResources(TBuiltInResource& resources) {
  resources = *GetDefaultResources();
}

EShLanguage FindLanguage(ShaderType type) {
  switch (type) {
    case ShaderTypeVertex:
      return EShLangVertex;
    case ShaderTypeFragment:
      return EShLangFragment;
    case ShaderTypeRayGen:
      return EShLangRayGen;
    case ShaderTypeClosestHit:
      return EShLangClosestHit;
    case ShaderTypeMiss:
      return EShLangMiss;
    case ShaderTypeAnyHit:
      return EShLangAnyHit;
    case ShaderTypeIntersection:
      return EShLangIntersect;
    case ShaderTypeCallable:
      return EShLangCallable;
    case ShaderTypeCompute:
      return EShLangCompute;
    default:
      throw std::runtime_error("Shader stage is not implemented yet");
  }
}

namespace {

// Feeds #include "name" from an IncludeResolver. Each result owns a copy of
// the text until glslang releases it.
class ResolverIncluder : public glslang::TShader::Includer {
 public:
  explicit ResolverIncluder(const IncludeResolver& resolver)
      : resolver_(resolver) {}

  IncludeResult* includeLocal(const char* header_name, const char*,
                              size_t) override {
    auto text = std::make_unique<std::string>();
    if (!resolver_ || !resolver_(header_name, *text)) {
      return nullptr;
    }
    std::string* owned = text.release();
    return new IncludeResult(header_name, owned->data(), owned->size(), owned);
  }

  void releaseInclude(IncludeResult* result) override {
    if (result) {
      delete static_cast<std::string*>(result->userData);
      delete result;
    }
  }

 private:
  const IncludeResolver& resolver_;
};

void ReportFailure(glslang::TShader& shader, std::string* log) {
  if (log) {
    *log = shader.getInfoLog();
    return;
  }
  puts(shader.getInfoLog());
  puts(shader.getInfoDebugLog());
  fflush(stdout);
}

}  // namespace

bool ShaderToSPV(ShaderType type, bool debug, const std::vector<char>& input,
                 const std::vector<std::string>& defines,
                 std::vector<uint32_t>& output, const IncludeResolver& include,
                 std::string* log) {
  LOG_INFO("Compiling shader...");
  EShLanguage stage = FindLanguage(type);
  glslang::TShader shader(stage);
  glslang::TProgram program;
  TBuiltInResource resources = {};
  InitResources(resources);

  shader.setEnvClient(glslang::EShClientVulkan, glslang::EShTargetVulkan_1_2);
  shader.setEnvTarget(glslang::EShTargetSpv, glslang::EShTargetSpv_1_4);
  shader.setDebugInfo(debug);

  std::string preamble;
  for (auto& d : defines) {
    preamble += "#define " + d + "\n";
  }
  shader.setPreamble(preamble.c_str());

  EShMessages messages = (EShMessages)(EShMsgSpvRules | EShMsgVulkanRules);
  const char* strings[] = {input.data()};
  const int lengths[] = {static_cast<int>(input.size())};
  shader.setStringsWithLengths(strings, lengths, std::size(strings));

  ResolverIncluder includer(include);
  if (!shader.parse(&resources, 450, true, messages, includer)) {
    ReportFailure(shader, log);
    return false;
  }

  program.addShader(&shader);

  if (!program.link(messages)) {
    ReportFailure(shader, log);
    return false;
  }
  glslang::SpvOptions opt{};
  opt.validate = true;
  if (!debug) {
    opt.stripDebugInfo = true;
  }
  glslang::GlslangToSpv(*program.getIntermediate(stage), output, &opt);
  return true;
}

bool CodeCache::Compile(const std::string& path, ShaderType type, bool debug,
                        const std::vector<char>& input,
                        const std::vector<std::string>& defines,
                        std::vector<uint32_t>& output,
                        const IncludeResolver& include, std::string* log) {
  std::string key = path + '\0' + std::to_string(type) + (debug ? "d" : "r");
  for (const std::string& define : defines) {
    key += '\0' + define;
  }
  key += std::string(2, '\0');
  key.append(input.begin(), input.end());

  {
    std::lock_guard lock(mutex_);
    auto found = entries_.find(key);
    if (found != entries_.end()) {
      const Entry& entry = found->second;
      std::string text;
      bool same = std::all_of(entry.includes.begin(), entry.includes.end(),
                              [&](const auto& file) {
                                return include && include(file.first, text) &&
                                       text == file.second;
                              });
      if (same) {
        output = entry.code;
        return true;
      }
    }
  }

  Entry entry;
  IncludeResolver remember = [&](const std::string& name, std::string& out) {
    if (!include || !include(name, out)) {
      return false;
    }
    entry.includes[name] = out;
    return true;
  };
  if (!ShaderToSPV(type, debug, input, defines, entry.code, remember, log)) {
    return false;
  }
  output = entry.code;
  std::lock_guard lock(mutex_);
  entries_[key] = std::move(entry);
  return true;
}

}  // namespace wiesel::spirv