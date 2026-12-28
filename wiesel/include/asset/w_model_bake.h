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

#include <memory>
#include <vector>

#include "asset/w_bake_cache.h"
#include "rendering/w_mesh.h"

namespace wiesel {

// Raise it when importing the same file gives another model.
inline constexpr uint32_t kModelBakeVersion = 1;

// Everything importing a model file makes, down to vertices and levels of
// detail. Materials and textures are only named, their handles are in the
// .meta (AssetLinks).
std::vector<uint8_t> SerializeModel(const Model& model);

// Null when the data is broken.
std::shared_ptr<Model> ParseModel(const std::vector<uint8_t>& data);

}  // namespace wiesel
