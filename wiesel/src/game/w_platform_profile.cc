//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "game/w_platform_profile.h"

namespace wiesel {

PlatformProfile PlatformProfile::Default(const std::string& name) {
  PlatformProfile profile;
  profile.name = name;
  if (name == kMobile) {
    profile.max_texture_size = 1024;
    profile.max_sky_size = 1024;
    profile.model_error = 0.005f;
    profile.sound_memory_mb = 128;
    profile.compact_sounds = true;
  }
  return profile;
}

void PlatformProfile::Read(const nlohmann::json& json) {
  max_texture_size = json.value("max_texture_size", max_texture_size);
  max_sky_size = json.value("max_sky_size", max_sky_size);
  model_error = json.value("model_error", model_error);
  sound_memory_mb = json.value("sound_memory_mb", sound_memory_mb);
  compact_sounds = json.value("compact_sounds", compact_sounds);
}

nlohmann::json PlatformProfile::Write() const {
  return {{"max_texture_size", max_texture_size},
          {"max_sky_size", max_sky_size},
          {"model_error", model_error},
          {"sound_memory_mb", sound_memory_mb},
          {"compact_sounds", compact_sounds}};
}

}  // namespace wiesel
