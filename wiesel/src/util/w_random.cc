//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "util/w_random.h"

#include <openssl/err.h>
#include <openssl/rand.h>

#include <random>

#include "util/w_logger.h"

namespace wiesel {

void FillRandom(std::span<uint8_t> out) {
  ERR_clear_error();
  if (RAND_bytes(out.data(), static_cast<int>(out.size())) == 1) {
    return;
  }
  const char* reason = ERR_reason_error_string(ERR_peek_last_error());
  LOG_WARN("OpenSSL has no random numbers ({}), taking those of the system",
           reason ? reason : "no reason given");
  ERR_clear_error();
  // Not seeded with anything, every number comes from the system.
  std::random_device system;
  for (uint8_t& byte : out) {
    byte = static_cast<uint8_t>(system());
  }
}

}  // namespace wiesel
