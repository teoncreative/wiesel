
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

#include "util/w_utils.h"
#include "w_pch.h"

namespace wiesel {

// The ways the SSAO shader looks from a surface, z along its normal, spread
// evenly over the half sphere. Its near and its far samples, the even and the
// odd ones, are spread evenly each.
std::array<glm::vec4, WIESEL_SSAO_KERNEL_SIZE> SsaoDirections();

// A turn around the normal for every pixel of a tile, as a direction. Every
// turn comes up once.
std::array<glm::vec4, WIESEL_SSAO_NOISE_DIM * WIESEL_SSAO_NOISE_DIM>
SsaoTurns();

}  // namespace wiesel
