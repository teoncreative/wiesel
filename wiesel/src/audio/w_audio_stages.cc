
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include "audio/w_audio_stages.h"

#include <cmath>
#include <numbers>

namespace wiesel {

void Ramp::Jump(float value) {
  value_ = value;
  target_ = value;
  left_ = 0;
}

void Ramp::To(float target, uint32_t frames) {
  if (frames == 0) {
    Jump(target);
    return;
  }
  target_ = target;
  left_ = frames;
  step_ = (target - value_) / static_cast<float>(frames);
}

float Ramp::Next() {
  if (left_ > 0) {
    left_--;
    value_ = left_ == 0 ? target_ : value_ + step_;
  }
  return value_;
}

GainStage::GainStage(std::vector<Side> channels, uint32_t sample_rate)
    : channels_(std::move(channels)),
      gains_(channels_.size(), 1.0f),
      sample_rate_(sample_rate) {}

uint32_t GainStage::Frames(float seconds) const {
  return static_cast<uint32_t>(std::max(seconds, kDeclickSeconds) *
                               static_cast<float>(sample_rate_));
}

void GainStage::FadeIn(float seconds) {
  fade_ramp_.Jump(0.0f);
  fade_ramp_.To(1.0f, Frames(seconds));
}

void GainStage::FadeOut(float seconds) {
  fade_out_ = Frames(seconds);
}

void GainStage::SetGains(float level, float pan) {
  // The near side stays as it is, so the middle is as loud as without a pan.
  const float left = level * std::min(1.0f - pan, 1.0f);
  const float right = level * std::min(1.0f + pan, 1.0f);
  for (size_t c = 0; c < channels_.size(); c++) {
    gains_[c] = channels_[c] == Side::Left    ? left
                : channels_[c] == Side::Right ? right
                                              : level;
  }
}

void GainStage::Process(const float* in, float* out, uint32_t frames) {
  const float volume = volume_.load(std::memory_order_relaxed);
  const float pan = pan_.load(std::memory_order_relaxed);
  if (!started_) {
    started_ = true;
    volume_ramp_.Jump(volume);
    pan_ramp_.Jump(pan);
  }
  if (volume != volume_ramp_.Target()) {
    volume_ramp_.To(volume, Frames(kDeclickSeconds));
  }
  if (pan != pan_ramp_.Target()) {
    pan_ramp_.To(pan, Frames(kDeclickSeconds));
  }
  if (const uint32_t fade = fade_out_.exchange(0)) {
    fade_ramp_.To(0.0f, fade);
  }

  const size_t channels = channels_.size();
  bool moving = true;
  for (uint32_t i = 0; i < frames; i++) {
    if (moving) {
      moving = volume_ramp_.IsMoving() || pan_ramp_.IsMoving() ||
               fade_ramp_.IsMoving();
      SetGains(volume_ramp_.Next() * fade_ramp_.Next(), pan_ramp_.Next());
    }
    for (size_t c = 0; c < channels; c++) {
      out[c] = in[c] * gains_[c];
    }
    in += channels;
    out += channels;
  }
  if (fade_ramp_.Target() == 0.0f && !fade_ramp_.IsMoving()) {
    silent_ = true;
  }
}

// Above this nothing is left to take away.
static constexpr float kOpenHz = 20000.0f;
// How often the filter follows a cutoff on its way, in frames.
static constexpr uint32_t kGlideStep = 16;
static constexpr float kGlideSeconds = 0.02f;

LowPass::LowPass(uint32_t channels, uint32_t sample_rate)
    : memory_(channels), sample_rate_(static_cast<float>(sample_rate)) {
  SetFrequency(kOpenHz);
}

// A state variable filter, which stays stable while its frequency moves.
void LowPass::SetFrequency(float hz) {
  frequency_ = hz;
  const float highest = sample_rate_ * 0.45f;
  const float g = std::tan(std::numbers::pi_v<float> *
                           std::min(hz, highest) / sample_rate_);
  const float k = std::numbers::sqrt2_v<float>;
  a1_ = 1.0f / (1.0f + g * (g + k));
  a2_ = g * a1_;
  a3_ = g * a2_;
}

void LowPass::Process(const float* in, float* out, uint32_t frames) {
  const float cutoff = cutoff_.load(std::memory_order_relaxed);
  const float goal =
      cutoff > 0.0f ? std::clamp(cutoff, 10.0f, kOpenHz) : kOpenHz;
  const float share =
      1.0f - std::exp(-static_cast<float>(kGlideStep) /
                      (kGlideSeconds * sample_rate_));
  const size_t channels = memory_.size();

  for (uint32_t i = 0; i < frames; i++) {
    if (i % kGlideStep == 0) {
      if (frequency_ != goal) {
        // In steps of pitch, which is how a glide is heard.
        const float next = frequency_ * std::pow(goal / frequency_, share);
        SetFrequency(std::abs(next / goal - 1.0f) < 0.001f ? goal : next);
      }
      const float wet =
          cutoff > 0.0f || frequency_ < kOpenHz * 0.9f ? 1.0f : 0.0f;
      if (wet != wet_.Target()) {
        wet_.To(wet, static_cast<uint32_t>(kDeclickSeconds * sample_rate_));
      }
    }
    const float wet = wet_.Next();
    for (size_t c = 0; c < channels; c++) {
      const float dry = in[c];
      Memory& memory = memory_[c];
      const float rest = dry - memory.low;
      const float band = a1_ * memory.band + a2_ * rest;
      const float low = memory.low + a2_ * memory.band + a3_ * rest;
      memory.band = 2.0f * band - memory.band;
      memory.low = 2.0f * low - memory.low;
      out[c] = wet == 0.0f ? dry : dry + (low - dry) * wet;
    }
    in += channels;
    out += channels;
  }
}

Echo::Echo(uint32_t channels, uint32_t sample_rate)
    : channels_(channels),
      sample_rate_(sample_rate),
      memory_(static_cast<size_t>(kLongestSeconds *
                                  static_cast<float>(sample_rate)) *
              channels) {}

void Echo::Set(float delay_seconds, float decay, float wet) {
  delay_ = static_cast<uint32_t>(
      std::clamp(delay_seconds, 0.001f, kLongestSeconds) *
      static_cast<float>(sample_rate_));
  // At one it would never end.
  decay_ = std::clamp(decay, 0.0f, 0.95f);
  wet_ = std::clamp(wet, 0.0f, 1.0f);
}

void Echo::Process(const float* in, float* out, uint32_t frames) {
  const uint32_t delay = delay_.load(std::memory_order_relaxed);
  const float decay = decay_.load(std::memory_order_relaxed);
  // Another delay waits until the echo cannot be heard.
  if (delay != current_delay_ && wet_ramp_.Target() == 0.0f &&
      !wet_ramp_.IsMoving()) {
    current_delay_ = delay;
    position_ = 0;
    std::fill(memory_.begin(), memory_.end(), 0.0f);
  }
  const float wet = delay == current_delay_ ? wet_.load() : 0.0f;
  if (wet != wet_ramp_.Target()) {
    wet_ramp_.To(wet, static_cast<uint32_t>(kDeclickSeconds *
                                            static_cast<float>(sample_rate_)));
  }
  for (uint32_t i = 0; i < frames; i++) {
    const float share = wet_ramp_.Next();
    float* memory = &memory_[static_cast<size_t>(position_) * channels_];
    for (uint32_t c = 0; c < channels_; c++) {
      const float dry = in[c];
      const float echo = memory[c];
      memory[c] = share == 0.0f ? dry : dry + echo * decay;
      out[c] = share == 0.0f ? dry : dry + (echo - dry) * share;
    }
    in += channels_;
    out += channels_;
    position_ = (position_ + 1) % current_delay_;
  }
}

static constexpr float kLimiterLatency = 0.003f;
static constexpr float kLimiterRelease = 0.12f;

Limiter::Limiter(uint32_t channels, uint32_t sample_rate)
    : channels_(channels),
      latency_(std::max(
          1u, static_cast<uint32_t>(kLimiterLatency *
                                    static_cast<float>(sample_rate)))),
      release_(1.0f - std::exp(-1.0f / (kLimiterRelease *
                                        static_cast<float>(sample_rate)))),
      delay_(static_cast<size_t>(latency_) * channels, 0.0f),
      // One more than the latency, for the peak and all frames before it.
      needs_(latency_ + 1),
      envelopes_(latency_, 1.0f),
      envelope_sum_(latency_),
      open_frames_(latency_) {}

float Limiter::LowestNeed(float gain) {
  const size_t capacity = needs_.size();
  if (need_count_ > 0 && needs_[first_need_].frame + latency_ < frame_) {
    first_need_ = (first_need_ + 1) % capacity;
    need_count_--;
  }
  while (need_count_ > 0 &&
         needs_[(first_need_ + need_count_ - 1) % capacity].gain >= gain) {
    need_count_--;
  }
  needs_[(first_need_ + need_count_) % capacity] = {frame_, gain};
  need_count_++;
  return needs_[first_need_].gain;
}

void Limiter::Process(const float* in, float* out, uint32_t frames) {
  for (uint32_t i = 0; i < frames; i++) {
    float peak = 0.0f;
    for (uint32_t c = 0; c < channels_; c++) {
      peak = std::max(peak, std::abs(in[c]));
    }
    const float need = LowestNeed(peak > kCeiling ? kCeiling / peak : 1.0f);

    envelope_ = std::min(need, envelope_ + (1.0f - envelope_) * release_);
    if (need == 1.0f && envelope_ > 0.9999f) {
      envelope_ = 1.0f;
    }
    envelope_sum_ += static_cast<double>(envelope_) - envelopes_[position_];
    envelopes_[position_] = envelope_;
    open_frames_ = envelope_ == 1.0f ? std::min(open_frames_ + 1, latency_) : 0;
    if (open_frames_ == latency_) {
      // Exact again, whatever rounding has left in the sum.
      envelope_sum_ = latency_;
    }

    const float gain = static_cast<float>(envelope_sum_ / latency_);
    float* late = &delay_[static_cast<size_t>(position_) * channels_];
    for (uint32_t c = 0; c < channels_; c++) {
      const float now = in[c];
      out[c] = late[c] * gain;
      late[c] = now;
    }
    in += channels_;
    out += channels_;
    position_ = (position_ + 1) % latency_;
    frame_++;
  }
}

}  // namespace wiesel
