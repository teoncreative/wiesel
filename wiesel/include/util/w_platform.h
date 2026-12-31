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

#ifdef __APPLE__
#include <TargetConditionals.h>
#endif

// Phones and tablets: one full screen window, no file dialogs, and no other
// programs to start.
#if defined(__ANDROID__) || (defined(__APPLE__) && TARGET_OS_IPHONE)
#define WIESEL_PHONE 1
#endif

namespace wiesel {

#ifdef WIESEL_PHONE
inline constexpr bool kIsPhone = true;
#else
inline constexpr bool kIsPhone = false;
#endif

}  // namespace wiesel
