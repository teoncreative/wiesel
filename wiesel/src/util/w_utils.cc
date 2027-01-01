
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "util/w_utils.h"

#include <openssl/sha.h>

#include "util/w_logger.h"
#include "w_engine.h"

namespace wiesel {

void ReportVulkanError(VkResult result, const char* file, int line) {
  // Once the GPU is lost, every call of every frame fails.
  static std::atomic<int> reports = 0;
  constexpr int kMostReports = 100;
  if (reports++ < kMostReports) {
    LOG_ERROR("Vulkan: {} in {}:{}", GetNameFromVulkanResult(result), file,
              line);
  }
}

std::string GetNameFromVulkanResult(VkResult error_code) {
  switch (error_code) {
#define STR(r) \
  case VK_##r: \
    return #r
    STR(NOT_READY);
    STR(TIMEOUT);
    STR(EVENT_SET);
    STR(EVENT_RESET);
    STR(INCOMPLETE);
    STR(ERROR_OUT_OF_HOST_MEMORY);
    STR(ERROR_OUT_OF_DEVICE_MEMORY);
    STR(ERROR_INITIALIZATION_FAILED);
    STR(ERROR_DEVICE_LOST);
    STR(ERROR_MEMORY_MAP_FAILED);
    STR(ERROR_LAYER_NOT_PRESENT);
    STR(ERROR_EXTENSION_NOT_PRESENT);
    STR(ERROR_FEATURE_NOT_PRESENT);
    STR(ERROR_INCOMPATIBLE_DRIVER);
    STR(ERROR_TOO_MANY_OBJECTS);
    STR(ERROR_FORMAT_NOT_SUPPORTED);
    STR(ERROR_SURFACE_LOST_KHR);
    STR(ERROR_NATIVE_WINDOW_IN_USE_KHR);
    STR(SUBOPTIMAL_KHR);
    STR(ERROR_OUT_OF_DATE_KHR);
    STR(ERROR_INCOMPATIBLE_DISPLAY_KHR);
    STR(ERROR_VALIDATION_FAILED_EXT);
    STR(ERROR_INVALID_SHADER_NV);
#undef STR
    default:
      return "UNKNOWN_ERROR";
  }
}

std::string Sha256Hex(std::string_view bytes) {
  std::array<unsigned char, SHA256_DIGEST_LENGTH> digest;
  SHA256(reinterpret_cast<const unsigned char*>(bytes.data()), bytes.size(),
         digest.data());
  std::string hex;
  for (unsigned char byte : digest) {
    std::format_to(std::back_inserter(hex), "{:02x}", byte);
  }
  return hex;
}

std::string TruncateUtf8(std::string_view text, size_t max_bytes) {
  if (text.size() > max_bytes) {
    // Bytes after the first one of a letter start with the bits 10.
    while (max_bytes > 0 &&
           (static_cast<unsigned char>(text[max_bytes]) & 0xC0) == 0x80) {
      max_bytes--;
    }
    text = text.substr(0, max_bytes);
  }
  return std::string(text);
}

std::vector<char> ReadVirtualFile(const std::string& virtual_path) {
  VfsFile file = Engine::vfs()->Open(virtual_path);
  return file.AsChars();
}

std::vector<uint32_t> ReadVirtualFileUint32(const std::string& virtual_path) {
  VfsFile file = Engine::vfs()->Open(virtual_path);
  return file.AsUint32();
}

std::string FormatVariableName(const std::string& name) {
  // Calculate final size
  size_t final_size = name.size();
  for (char c : name) {
    if (c == '_') {
      final_size--;  // underscore becomes space, next char becomes uppercase
    }
  }

  std::string result;
  result.reserve(final_size);

  for (size_t i = 0; i < name.size(); i++) {
    if (name[i] == '_' && i + 1 < name.size()) {
      result += ' ';
      result += std::toupper(name[i + 1]);
      i++;
    } else if (name[i] != '_') {
      result += name[i];
    }
  }

  return result;
}

}  // namespace wiesel
