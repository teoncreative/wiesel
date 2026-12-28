
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "rendering/w_shader.h"
#include "util/w_spirv.h"

#include "w_engine.h"

namespace wiesel {

VkShaderStageFlagBits GetShaderFlagBitsByType(ShaderType type) {
  switch (type) {
    case ShaderTypeVertex:
      return VK_SHADER_STAGE_VERTEX_BIT;
    case ShaderTypeFragment:
      return VK_SHADER_STAGE_FRAGMENT_BIT;
    case ShaderTypeRayGen:
      return VK_SHADER_STAGE_RAYGEN_BIT_KHR;
    case ShaderTypeClosestHit:
      return VK_SHADER_STAGE_CLOSEST_HIT_BIT_KHR;
    case ShaderTypeMiss:
      return VK_SHADER_STAGE_MISS_BIT_KHR;
    case ShaderTypeAnyHit:
      return VK_SHADER_STAGE_ANY_HIT_BIT_KHR;
    case ShaderTypeIntersection:
      return VK_SHADER_STAGE_INTERSECTION_BIT_KHR;
    case ShaderTypeCallable:
      return VK_SHADER_STAGE_CALLABLE_BIT_KHR;
    case ShaderTypeCompute:
      return VK_SHADER_STAGE_COMPUTE_BIT;
    default:
      return VK_SHADER_STAGE_FLAG_BITS_MAX_ENUM;
  }
}

namespace {

// TOCHECK: includes have only been resolved by the tests' own reader so
// far. Every mesh shader has one now, so a mistake here shows at startup.
bool ReadInclude(const std::string& shader_path, const std::string& name,
                 std::string& out) {
  VfsFile file = Engine::vfs()->Open(ResolveShaderIncludePath(shader_path, name));
  if (!file) {
    return false;
  }
  auto chars = file.AsChars();
  out.assign(chars.begin(), chars.end());
  return true;
}

// The SPIR-V of a shader: compiled from its source, or read as it is.
bool LoadShaderCode(const ShaderProperties& properties,
                    std::vector<uint32_t>& code, std::string* log) {
  if (properties.source == ShaderSourcePrecompiled) {
    if (!properties.defines.empty()) {
      LOG_WARN(
          "Defines for shader was not empty but the shader is precompiled. "
          "Defines might not be matching.");
    }
    code = ReadVirtualFileUint32(properties.virtual_path);
    return true;
  }
  if (properties.source != ShaderSourceSource) {
    throw std::runtime_error("Shader source not implemented!");
  }
  std::vector<char> data =
      properties.source_text.empty()
          ? ReadVirtualFile(properties.virtual_path)
          : std::vector<char>(properties.source_text.begin(),
                              properties.source_text.end());
#ifdef DEBUG
  bool debug = true;
#else
  bool debug = false;
#endif
  spirv::IncludeResolver include = [&properties](const std::string& name,
                                                 std::string& out) {
    return ReadInclude(properties.virtual_path, name, out);
  };
  static spirv::CodeCache cache;
  return cache.Compile(properties.virtual_path, properties.type, debug, data,
                       properties.defines, code, include, log);
}

}  // namespace

std::string ResolveShaderIncludePath(const std::string& shader_path,
                                     const std::string& name) {
  if (name.find("://") != std::string::npos) {
    return name;
  }
  size_t slash = shader_path.rfind('/');
  if (slash == std::string::npos) {
    return name;
  }
  return shader_path.substr(0, slash + 1) + name;
}

Shader::Shader(ShaderProperties properties) : properties_(properties) {
  std::vector<uint32_t> code{};
  std::string log;
  if (!LoadShaderCode(properties_, code, &log)) {
    throw std::runtime_error("Failed to compile shader " +
                             properties_.virtual_path + ":\n" + log);
  }
  CreateModule(code);
}

Shader::Shader(ShaderProperties properties, const std::vector<uint32_t>& code)
    : properties_(std::move(properties)) {
  CreateModule(code);
}

std::shared_ptr<Shader> Shader::TryCreate(ShaderProperties properties,
                                          std::string* log) {
  std::vector<uint32_t> code{};
  if (!LoadShaderCode(properties, code, log)) {
    return nullptr;
  }
  return std::shared_ptr<Shader>(new Shader(std::move(properties), code));
}

void Shader::CreateModule(const std::vector<uint32_t>& code) {
  LOG_DEBUG("Creating shader with lang: {}, type: {}, source: {} {}, main: {}",
            std::to_string(properties_.lang), std::to_string(properties_.type),
            std::to_string(properties_.source), properties_.virtual_path,
            properties_.main);
  VkShaderModuleCreateInfo createInfo{};
  createInfo.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
  createInfo.codeSize = code.size() * 4;
  createInfo.pCode = code.data();
  WIESEL_CHECK_VKRESULT(
      vkCreateShaderModule(Engine::renderer()->GetLogicalDevice(), &createInfo,
                           nullptr, &shader_module_));
}

Shader::~Shader() {
  vkDestroyShaderModule(Engine::renderer()->GetLogicalDevice(), shader_module_,
                        nullptr);
}

}  // namespace wiesel