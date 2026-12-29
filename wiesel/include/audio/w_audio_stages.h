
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

#include <atomic>

#include "w_pch.h"

// The stages of the mix that miniaudio does not have. They work on interleaved
// floats and know no audio library, so tests drive them directly. Setters may
// be called from any thread, Process only from the one that mixes. `in` and
// `out` may be the same.
namespace wiesel {

// How long a change takes at least. Anything that jumps in less can be heard
// as a click.
constexpr float kDeclickSeconds = 0.01f;

// Goes to a value in a straight line.
class Ramp {
 public:
  explicit Ramp(float value) : value_(value), target_(value) {}

  void Jump(float value);
  void To(float target, uint32_t frames);
  // The value for the next frame.
  float Next();

  float Target() const { return target_; }
  bool IsMoving() const { return left_ > 0; }

 private:
  float value_;
  float target_;
  float step_ = 0.0f;
  uint32_t left_ = 0;
};

// Volume, pan and fades of a sound or a bus.
class GainStage {
 public:
  // Which side of the listener a channel is on.
  enum class Side : uint8_t { Middle, Left, Right };

  GainStage(std::vector<Side> channels, uint32_t sample_rate);

  // Without a ramp when nothing has been played yet.
  void SetVolume(float volume) { volume_ = volume; }
  // From -1, only the left side, to 1, only the right one.
  void SetPan(float pan) { pan_ = pan; }

  // Before the first frame only.
  void FadeIn(float seconds);
  void FadeOut(float seconds);
  // True once it has faded out.
  bool IsSilent() const { return silent_; }

  void Process(const float* in, float* out, uint32_t frames);

 private:
  uint32_t Frames(float seconds) const;
  void SetGains(float level, float pan);

  std::vector<Side> channels_;
  // Of the current frame, one for each channel.
  std::vector<float> gains_;
  uint32_t sample_rate_;

  std::atomic<float> volume_ = 1.0f;
  std::atomic<float> pan_ = 0.0f;
  // Frames of a fade out that has been asked for, zero without one.
  std::atomic<uint32_t> fade_out_ = 0;
  std::atomic<bool> silent_ = false;

  // The rest belongs to the thread that mixes.
  Ramp volume_ramp_{1.0f};
  Ramp pan_ramp_{0.0f};
  Ramp fade_ramp_{1.0f};
  bool started_ = false;
};

// Takes away what is above a frequency, 12 dB per octave.
class LowPass {
 public:
  LowPass(uint32_t channels, uint32_t sample_rate);

  // In Hz. Zero lets everything through. Glides there.
  void SetCutoff(float hz) { cutoff_ = hz; }

  void Process(const float* in, float* out, uint32_t frames);

 private:
  struct Memory {
    float band = 0.0f;
    float low = 0.0f;
  };

  void SetFrequency(float hz);

  std::vector<Memory> memory_;
  float sample_rate_;
  std::atomic<float> cutoff_ = 0.0f;

  float frequency_;
  float a1_ = 0.0f;
  float a2_ = 0.0f;
  float a3_ = 0.0f;
  // How much of what comes out went through the filter.
  Ramp wet_{0.0f};
};

// Repeats what comes in, quieter each time.
class Echo {
 public:
  Echo(uint32_t channels, uint32_t sample_rate);

  // `decay` is how loud each repeat is compared to the one before, `wet` how
  // much of what comes out is echo, zero for none.
  void Set(float delay_seconds, float decay, float wet);
  void Clear() { wet_ = 0.0f; }

  void Process(const float* in, float* out, uint32_t frames);

 private:
  static constexpr float kLongestSeconds = 2.0f;

  uint32_t channels_;
  uint32_t sample_rate_;
  std::atomic<uint32_t> delay_ = 1;
  std::atomic<float> decay_ = 0.0f;
  std::atomic<float> wet_ = 0.0f;

  // What came in and its repeats, `current_delay_` frames of it.
  std::vector<float> memory_;
  uint32_t current_delay_ = 1;
  uint32_t position_ = 0;
  Ramp wet_ramp_{0.0f};
};

// Keeps peaks under a ceiling by turning everything down for a moment. It sees
// them coming, so what comes out is late by `Latency` frames. Whatever stays
// below the ceiling passes unchanged.
class Limiter {
 public:
  Limiter(uint32_t channels, uint32_t sample_rate);

  // -1 dB, which leaves room for what a converter makes of the peaks.
  static constexpr float kCeiling = 0.891f;

  uint32_t Latency() const { return latency_; }

  void Process(const float* in, float* out, uint32_t frames);

 private:
  struct Need {
    uint64_t frame;
    float gain;
  };

  // The lowest gain a peak within the latency asks for.
  float LowestNeed(float gain);

  uint32_t channels_;
  uint32_t latency_;
  float release_;

  // What came in, one latency ago.
  std::vector<float> delay_;
  // A ring of gains that rise from the oldest to the newest.
  std::vector<Need> needs_;
  size_t first_need_ = 0;
  size_t need_count_ = 0;

  // The gain falls at once and rises slowly. The mean over a latency makes the
  // fall a slope that ends in time for the peak.
  float envelope_ = 1.0f;
  std::vector<float> envelopes_;
  double envelope_sum_;
  uint32_t open_frames_ = 0;

  uint64_t frame_ = 0;
  uint32_t position_ = 0;
};

}  // namespace wiesel
