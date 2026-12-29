
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "audio/w_wav_writer.h"

#include <cmath>

namespace wiesel {

static constexpr uint32_t kBytesPerSample = 3;
static constexpr uint32_t kHeaderBytes = 44;

WavWriter::~WavWriter() {
  Close();
}

bool WavWriter::Open(const std::filesystem::path& path, uint16_t channels,
                     uint32_t sample_rate) {
  Close();
  file_.open(path, std::ios::binary | std::ios::trunc);
  if (!file_) {
    return false;
  }
  channels_ = channels;
  sample_rate_ = sample_rate;
  data_bytes_ = 0;
  WriteHeader();
  return true;
}

void WavWriter::WriteHeader() {
  std::string header;
  auto put = [&header](uint32_t value, int bytes) {
    for (int i = 0; i < bytes; i++) {
      header += static_cast<char>(value >> (8 * i));
    }
  };
  const uint32_t frame_bytes = channels_ * kBytesPerSample;
  header += "RIFF";
  put(kHeaderBytes - 8 + data_bytes_, 4);
  header += "WAVEfmt ";
  put(16, 4);
  put(1, 2);  // PCM
  put(channels_, 2);
  put(sample_rate_, 4);
  put(sample_rate_ * frame_bytes, 4);
  put(frame_bytes, 2);
  put(kBytesPerSample * 8, 2);
  header += "data";
  put(data_bytes_, 4);

  file_.seekp(0);
  file_.write(header.data(), static_cast<std::streamsize>(header.size()));
  file_.seekp(0, std::ios::end);
  file_.flush();
  frames_since_header_ = 0;
}

void WavWriter::Write(const float* samples, uint32_t frames) {
  if (!IsOpen()) {
    return;
  }
  const size_t count = static_cast<size_t>(frames) * channels_;
  bytes_.resize(count * kBytesPerSample);
  for (size_t i = 0; i < count; i++) {
    const auto value = static_cast<int32_t>(
        std::lround(std::clamp(samples[i], -1.0f, 1.0f) * 8388607.0f));
    for (uint32_t b = 0; b < kBytesPerSample; b++) {
      bytes_[i * kBytesPerSample + b] = static_cast<uint8_t>(value >> (8 * b));
    }
  }
  file_.write(reinterpret_cast<const char*>(bytes_.data()),
              static_cast<std::streamsize>(bytes_.size()));
  data_bytes_ += static_cast<uint32_t>(bytes_.size());
  frames_since_header_ += frames;
  if (frames_since_header_ >= sample_rate_ / 2) {
    WriteHeader();
  }
}

void WavWriter::Close() {
  if (!IsOpen()) {
    return;
  }
  // The chunk has to end on an even byte.
  if (data_bytes_ % 2 != 0) {
    file_.put(0);
  }
  WriteHeader();
  file_.close();
}

}  // namespace wiesel
