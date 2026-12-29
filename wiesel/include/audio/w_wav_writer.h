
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

#include "w_pch.h"

namespace wiesel {

// Writes sound to a wav file, 24 bit. The file is brought up to date twice a
// second, so a game that gets killed leaves one that can be played.
class WavWriter {
 public:
  WavWriter() = default;
  ~WavWriter();

  WavWriter(const WavWriter&) = delete;
  WavWriter& operator=(const WavWriter&) = delete;

  bool Open(const std::filesystem::path& path, uint16_t channels,
            uint32_t sample_rate);
  bool IsOpen() const { return file_.is_open(); }

  // Interleaved, from -1 to 1.
  void Write(const float* samples, uint32_t frames);
  void Close();

 private:
  void WriteHeader();

  std::ofstream file_;
  uint16_t channels_ = 0;
  uint32_t sample_rate_ = 0;
  uint32_t data_bytes_ = 0;
  uint32_t frames_since_header_ = 0;
  std::vector<uint8_t> bytes_;
};

}  // namespace wiesel
