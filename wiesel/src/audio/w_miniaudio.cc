//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

// The code of miniaudio, on its own because it is Objective-C on a phone.

// It reads .ogg only when it sees the Vorbis decoder.
#define STB_VORBIS_HEADER_ONLY
#include <stb_vorbis.c>

#define MINIAUDIO_IMPLEMENTATION
#include <miniaudio.h>

// The decoder itself. Last, since it defines macros with very short names.
#undef STB_VORBIS_HEADER_ONLY
#include <stb_vorbis.c>
