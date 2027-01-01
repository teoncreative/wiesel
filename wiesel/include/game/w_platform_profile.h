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

#include <cstdint>
#include <nlohmann/json.hpp>
#include <string>

namespace wiesel {

// What an export for a kind of device leaves out of the assets. The project
// keeps everything, so do exports for computers, whose profile has no name.
struct PlatformProfile {
  static constexpr const char* kMobile = "mobile";  // phones and tablets

  std::string name;

  // The longest side in pixels, 0 for as large as they are. A texture can have
  // a limit of its own (TextureAssetProperties::max_sizes). Sprites and the
  // pictures of user interfaces stay as they are.
  uint32_t max_texture_size = 0;
  uint32_t max_sky_size = 0;  // of one of the six sides

  // Models start with the coarsest level that is off by at most this share of
  // their size.
  float model_error = 0.0f;

  // Sounds are unpacked before they play. Past this the ones that were not
  // heard for the longest time go, and are unpacked again when needed.
  uint32_t sound_memory_mb = 256;
  // Keep them with 16 bits, which halves them, instead of all they have.
  bool compact_sounds = false;

  // The one the engine has for a name, a mobile one for example. An unknown
  // name gives one that leaves nothing out.
  static PlatformProfile Default(const std::string& name);

  // Takes over what `json` sets.
  void Read(const nlohmann::json& json);
  nlohmann::json Write() const;
};

}  // namespace wiesel
