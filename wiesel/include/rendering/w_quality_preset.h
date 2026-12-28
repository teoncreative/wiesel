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

#include "w_pch.h"

namespace wiesel {

struct RendererOptions;

// How much a player's machine is asked to do. The values are the ones of
// QualityPreset in C#.
enum class QualityPreset : int { Low = 0, Medium = 1, High = 2, Ultra = 3 };

// Sets every option that trades looks for speed. What makes up the look of a
// game (exposure, bloom, ambient light, motion blur, toon) stays as it is.
void ApplyQualityPreset(RendererOptions& options, QualityPreset preset);

// A first guess for a machine nobody has set up yet.
QualityPreset RecommendQualityPreset(VkPhysicalDeviceType device_type,
                                     uint64_t device_memory);

}  // namespace wiesel
