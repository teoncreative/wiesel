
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

#include "asset/w_asset_handle.h"
#include "w_pch.h"

namespace wiesel {

enum class AudioBus : int {
  Master = 0,
  SFX = 1,
  Music = 2,
  // What a place sounds like. Follows the volume of SFX.
  Ambience = 3,
};

class SoundHandle {
 public:
  SoundHandle() = default;
  // From its number, which is what scripts keep.
  explicit SoundHandle(uint64_t id) : id_(id) {}

  bool IsValid() const { return id_ != 0; }

  uint64_t Id() const { return id_; }

 private:
  uint64_t id_ = 0;
};

struct SoundParams {
  AudioBus bus = AudioBus::SFX;
  float volume = 1.0f;
  float pitch = 1.0f;
  float pan = 0.0f;  // -1 = left, 1 = right
  bool loop = false;
  float fade_in = 0.0f;        // in seconds
  float spatial_blend = 0.0f;  // 0 = 2D, 1 = fully 3D
  glm::vec3 position = {0, 0, 0};
  float min_distance = 1.0f;
  float max_distance = 100.0f;
};

struct AudioConfig {
  // Without one nothing can be heard and the mix is only made when somebody
  // asks for it, with ReadMix or by recording.
  bool device = true;
  // A wav file for the mix. Needs no device, Update writes as much as the
  // time that has passed.
  std::filesystem::path record_to;
};

// Plays sounds. Sounds go to their bus, the buses to the master, and a limiter
// at the end keeps many of them at once from clipping. Changes of volume and
// pan, starts with a fade and stops take 10 ms or longer, so they do not click.
//
// A clip is decoded once and kept in memory, until there are too many. Long
// ones are read from the file while they play.
//
// Audio backend is entirely hidden behind the implementation.
class AudioManager {
 public:
  AudioManager();
  ~AudioManager();

  bool Init(const AudioConfig& config = {});
  void Shutdown();

  // Decodes a clip on another thread, so that its first Play does not have to.
  void Preload(const AssetHandle& clip);

  // The handle can be used for as long as the caller likes. Once the sound is
  // over, everything that takes one does nothing.
  SoundHandle Play(const AssetHandle& clip, const SoundParams& params = {});

  // Fire-and-forget convenience
  void PlaySound(const AssetHandle& clip, AudioBus bus = AudioBus::SFX,
                 float volume = 1.0f);

  // Fire-and-forget 3D
  void PlaySoundAt(const AssetHandle& clip, const glm::vec3& position,
                   AudioBus bus = AudioBus::SFX, float volume = 1.0f,
                   float min_distance = 1.0f, float max_distance = 100.0f,
                   float pitch = 1.0f);

  // Fades out over so many seconds.
  void Stop(SoundHandle handle, float fade = 0.0f);
  // At once. Also gives the music back its level and all its frequencies.
  void StopAll();
  // How much memory unpacked clips may take before the oldest go, and whether
  // to keep them with 16 bits. For what is unpacked from now on.
  void SetClipMemory(size_t bytes, bool compact);

  // Everything stands still and is silent until it goes on where it was.
  void SetSuspended(bool suspended);

  // False once the sound is over or was told to stop.
  bool IsPlaying(SoundHandle handle) const;

  void SetSoundPosition(SoundHandle handle, const glm::vec3& position);
  void SetSoundVolume(SoundHandle handle, float volume);
  void SetSoundPitch(SoundHandle handle, float pitch);
  void SetSoundPan(SoundHandle handle, float pan);
  // As they were set, zero for a sound that is over.
  float GetSoundVolume(SoundHandle handle) const;
  float GetSoundPitch(SoundHandle handle) const;
  float GetSoundPan(SoundHandle handle) const;

  // Music (auto-loops). Crosses over from the previous one in `fade` seconds.
  void PlayMusic(const AssetHandle& clip, float volume = 1.0f,
                 float fade = 0.0f);
  void StopMusic(float fade = 0.0f);
  bool IsMusicPlaying() const;

  // What the game does to its music, on top of the volume the player chose.
  void SetMusicLevel(float level);  // 0.0 - 1.0
  float GetMusicLevel() const;
  // Takes away what is above, in Hz. Zero is off.
  void SetMusicCutoff(float hz);
  float GetMusicCutoff() const;

  // Volume (0.0 - 1.0)
  void SetMasterVolume(float volume);
  void SetSFXVolume(float volume);
  void SetMusicVolume(float volume);
  float GetMasterVolume() const;
  float GetSFXVolume() const;
  float GetMusicVolume() const;

  // 3D listener
  void SetListenerPosition(const glm::vec3& position);
  void SetListenerDirection(const glm::vec3& forward, const glm::vec3& up);

  // Reverb (delay-based)
  void SetReverb(float delay_ms, float decay, float wet);
  void ClearReverb();

  // Once per frame. Lets go of sounds that are over, and records.
  void Update(float delta_time);

  // Mixes the next frames, two channels each. Only without a device.
  void ReadMix(std::span<float> samples);
  uint32_t GetSampleRate() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

// ECS component - the "speaker" on an entity.
// Has its own spatial/volume settings. Can play its default clip or any clip.
struct AudioSourceComponent {
  // Default clip (serialized as asset handle)
  AssetHandle clip;

  // Source settings
  AudioBus bus = AudioBus::SFX;
  float volume = 1.0f;
  float pitch = 1.0f;
  bool loop = false;
  bool play_on_start = false;
  bool mute = false;
  float spatial_blend = 0.0f;  // 0 = fully 2D, 1 = fully 3D
  float min_distance = 1.0f;
  float max_distance = 100.0f;

  // Runtime state (not serialized)
  SoundHandle playing_handle_;
  bool started_ = false;

  // Build SoundParams from this source's settings + a world position
  SoundParams MakeParams(const glm::vec3& position) const {
    SoundParams p;
    p.bus = bus;
    p.volume = volume;
    p.pitch = pitch;
    p.loop = loop;
    p.spatial_blend = spatial_blend;
    p.position = position;
    p.min_distance = min_distance;
    p.max_distance = max_distance;
    return p;
  }
};

// ECS component - defines a zone where reverb/echo is applied.
// Uses the entity's transform position + radius to define the area.
struct ReverbZoneComponent {
  float radius = 10.0f;     // zone radius
  float delay_ms = 150.0f;  // echo delay in milliseconds
  float decay = 0.4f;       // how much each echo repeats (0-1)
  float wet = 0.5f;  // wet/dry mix when fully inside (0 = dry, 1 = full reverb)

  // Runtime
  bool active_ = false;
};

}  // namespace wiesel