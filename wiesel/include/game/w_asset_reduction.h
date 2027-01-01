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
#include <optional>
#include <string>
#include <vector>

namespace wiesel {

struct Model;
struct TextureImage;

// Makes assets smaller for a PlatformProfile. What there is of them stays the
// same, only the finest part goes. Each tells whether anything was left out.

// Leaves out the largest levels until no side is longer than `max_size`.
bool ReduceTexture(TextureImage& image, uint32_t max_size);

// Lets every mesh start with its coarsest level that is off by at most `error`
// of its size, and drops the vertices nobody needs then.
bool ReduceModel(Model& model, float error);

// The picture file of a sky with sides of at most `max_size`. Nothing when it
// is small enough or cannot be read.
std::optional<std::vector<uint8_t>> ReduceSkyPicture(
    const std::string& vfs_path, uint32_t max_size);

}  // namespace wiesel
