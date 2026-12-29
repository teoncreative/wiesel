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
#include <span>

namespace wiesel {

// Fills `out` with bytes nobody can guess, for keys and the like. From OpenSSL,
// or from the system when that has none to give. Throws when neither has.
void FillRandom(std::span<uint8_t> out);

}  // namespace wiesel
