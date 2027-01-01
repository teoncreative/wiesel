
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include <array>
#include <cmath>
#include <cstring>
#include <numbers>
#include <span>

#include "audio/w_audio.h"
#include "audio/w_audio_stages.h"
#include "audio/w_wav_writer.h"
#include "game/w_asset_export.h"
#include "asset/w_asset_registry.h"
#include "w_import_folder.h"
#include "w_test.h"

using namespace wiesel;

namespace {

constexpr uint32_t kRate = 48000;

std::vector<float> Tone(float hz, float seconds, float volume = 0.5f,
                        uint32_t rate = kRate) {
  const auto frames = static_cast<size_t>(std::lround(
      seconds * static_cast<float>(rate)));
  std::vector<float> samples;
  for (size_t i = 0; i < frames; i++) {
    const double turn = static_cast<double>(i) * hz / rate;
    const auto value = static_cast<float>(
        volume * std::sin(2.0 * std::numbers::pi * turn));
    samples.push_back(value);
    samples.push_back(value);
  }
  return samples;
}

float Peak(std::span<const float> samples) {
  float peak = 0.0f;
  for (float sample : samples) {
    peak = std::max(peak, std::abs(sample));
  }
  return peak;
}

// The mean power of one side, as a level of a sine.
float Level(std::span<const float> samples, size_t side) {
  double sum = 0.0;
  for (size_t i = side; i < samples.size(); i += 2) {
    sum += static_cast<double>(samples[i]) * samples[i];
  }
  return static_cast<float>(
      std::sqrt(2.0 * sum / static_cast<double>(samples.size() / 2)));
}

// The largest step from one sample to the next, which is what a click is.
float Step(std::span<const float> samples) {
  float step = 0.0f;
  for (size_t i = 2; i < samples.size(); i++) {
    step = std::max(step, std::abs(samples[i] - samples[i - 2]));
  }
  return step;
}

float ToneStep(float hz, float volume) {
  return volume * 2.0f * std::numbers::pi_v<float> * hz / kRate;
}

// A game folder with sounds in it, and the mix they make without a device.
struct Player {
  explicit Player(const char* name) : folder(name) {
    InitializeAssetRegistry();
    EngineThreads() = std::make_unique<urkern::ThreadPool>(2);
    audio.Init({.device = false});
  }

  ~Player() {
    audio.Shutdown();
    EngineThreads().reset();
  }

  AssetHandle Add(const std::string& name, const std::vector<float>& samples,
                  uint16_t channels = 2, uint32_t rate = kRate) const {
    std::filesystem::create_directories((folder.root / name).parent_path());
    WavWriter writer;
    writer.Open(folder.root / name, channels, rate);
    writer.Write(samples.data(),
                 static_cast<uint32_t>(samples.size() / channels));
    writer.Close();
    return folder.Import(name, AssetType::Audio);
  }

  // What comes next, a frame of the game at a time.
  std::vector<float> Hear(float seconds) {
    std::vector<float> heard;
    const auto total = static_cast<size_t>(
        std::lround(seconds * static_cast<float>(kRate)));
    for (size_t frames = 0; frames < total;) {
      const size_t part = std::min<size_t>(800, total - frames);
      audio.Update(0.0f);
      const size_t start = heard.size();
      heard.resize(start + part * 2);
      audio.ReadMix(std::span(heard).subspan(start));
      frames += part;
    }
    return heard;
  }

  ImportFolder folder;
  AudioManager audio;
};

// How late a sound is, in samples: the limiter, and one frame for the pitch.
size_t Latency() {
  return size_t{2} * (Limiter(2, kRate).Latency() + 1);
}

}  // namespace

WIESEL_TEST(AQuietSoundComesOutUnchanged) {
  Player player("audio_quiet");
  // Not a multiple of any buffer, so that a lost end would show.
  std::vector<float> samples = Tone(440.0f, 0.1f, 0.3f);
  samples.resize(samples.size() - 246);
  const AssetHandle clip = player.Add("tone.wav", samples);
  player.audio.Play(clip);
  const std::vector<float> heard = player.Hear(0.2f);
  const size_t late = Latency();
  float worst = 0.0f;
  for (size_t i = 0; i < heard.size(); i++) {
    // That frame is missing at the end.
    const bool inside = i >= late && i - late < samples.size() - 2;
    const float expected = inside ? samples[i - late] : 0.0f;
    worst = std::max(worst, std::abs(heard[i] - expected));
  }
  // The file has 24 bits.
  EXPECT_LT(worst, 1.0f / 4000000.0f);
}

WIESEL_TEST(ASoundShorterThanABufferIsHeard) {
  Player player("audio_short");
  const AssetHandle clip =
      player.Add("tick.wav", std::vector<float>(100, 0.25f));
  player.audio.Play(clip);
  const std::vector<float> heard = player.Hear(0.05f);
  double sum = 0.0;
  for (float sample : heard) {
    sum += sample;
  }
  EXPECT_NEAR(sum, 25.0, 0.51);
}

WIESEL_TEST(ManyLoudSoundsStayUnderTheCeiling) {
  Player player("audio_loud");
  std::vector<AssetHandle> clips;
  for (int i = 0; i < 40; i++) {
    clips.push_back(player.Add("tone" + std::to_string(i) + ".wav",
                               Tone(80.0f + 37.0f * i, 0.4f, 1.0f)));
  }
  player.Hear(0.05f);
  for (const AssetHandle& clip : clips) {
    player.audio.Play(clip);
  }
  const std::vector<float> loud = player.Hear(0.5f);
  EXPECT_LT(Peak(loud), Limiter::kCeiling + 0.0001f);
  EXPECT_GT(Peak(loud), 0.5f);
  // And lets go again.
  player.Hear(1.0f);
  player.audio.Play(clips[5], {.volume = 0.2f});
  EXPECT_NEAR(Level(player.Hear(0.3f), 0), 0.2f, 0.01f);
}

WIESEL_TEST(TheLimiterCatchesTheFirstPeak) {
  Limiter limiter(1, kRate);
  std::vector<float> samples(4000, 0.1f);
  samples[1000] = -20.0f;
  samples[3000] = 5.0f;
  samples[3001] = 30.0f;
  std::vector<float> out(samples.size());
  // In blocks of any size.
  for (size_t i = 0; i < samples.size(); i += 77) {
    const size_t count = std::min<size_t>(77, samples.size() - i);
    limiter.Process(&samples[i], &out[i], static_cast<uint32_t>(count));
  }
  EXPECT_LT(Peak(out), Limiter::kCeiling + 0.0001f);
  EXPECT_NEAR(out[1000 + limiter.Latency()], -Limiter::kCeiling, 0.01f);
  EXPECT_NEAR(out[3001 + limiter.Latency()], Limiter::kCeiling, 0.01f);
  // Untouched until the peak is within the latency.
  EXPECT_TRUE(out[999] == 0.1f);
}

WIESEL_TEST(ChangingASoundDoesNotClick) {
  Player player("audio_click");
  constexpr float kHz = 100.0f;
  const AssetHandle clip = player.Add("tone.wav", Tone(kHz, 1.0f, 0.5f));
  const SoundHandle sound = player.audio.Play(clip, {.loop = true});
  // The tone alone, and what 10 ms from one end to the other add to it.
  const float most = ToneStep(kHz, 0.5f) + 0.5f * 2.0f / 480.0f;
  player.Hear(0.1f);
  EXPECT_LT(Step(player.Hear(0.05f)), most);

  player.audio.SetSoundVolume(sound, 0.1f);
  player.audio.SetSoundPan(sound, -1.0f);
  std::vector<float> heard = player.Hear(0.2f);
  EXPECT_LT(Step(heard), most);
  EXPECT_NEAR(Level(std::span(heard).last(9600), 0), 0.05f, 0.001f);
  EXPECT_NEAR(Level(std::span(heard).last(9600), 1), 0.0f, 0.0001f);

  player.audio.SetSoundPan(sound, 1.0f);
  player.audio.SetSoundVolume(sound, 1.0f);
  heard = player.Hear(0.2f);
  EXPECT_LT(Step(heard), most);
  EXPECT_NEAR(Level(std::span(heard).last(9600), 1), 0.5f, 0.001f);

  player.audio.SetSFXVolume(0.0f);
  EXPECT_LT(Step(player.Hear(0.1f)), most);
  player.audio.SetSFXVolume(1.0f);
  EXPECT_LT(Step(player.Hear(0.1f)), most);

  // Wherever the tone happens to be.
  player.Hear(0.0026f);
  player.audio.Stop(sound);
  EXPECT_TRUE(!player.audio.IsPlaying(sound));
  heard = player.Hear(0.1f);
  EXPECT_LT(Step(heard), most);
  EXPECT_NEAR(Peak(std::span(heard).last(4800)), 0.0f, 0.0001f);
}

WIESEL_TEST(FadesTakeAsLongAsAsked) {
  Player player("audio_fade");
  const AssetHandle clip = player.Add("tone.wav", Tone(1000.0f, 0.5f, 0.5f));
  const SoundHandle sound =
      player.audio.Play(clip, {.loop = true, .fade_in = 1.0f});
  EXPECT_NEAR(Level(player.Hear(0.1f), 0), 0.03f, 0.01f);
  player.Hear(0.35f);
  EXPECT_NEAR(Level(player.Hear(0.1f), 0), 0.25f, 0.02f);
  // Stopped on its way up it goes down from where it is.
  player.audio.Stop(sound, 0.5f);
  EXPECT_NEAR(Level(player.Hear(0.02f), 0), 0.27f, 0.02f);
  player.Hear(0.22f);
  EXPECT_NEAR(Level(player.Hear(0.02f), 0), 0.14f, 0.02f);
  player.Hear(0.25f);
  EXPECT_NEAR(Peak(player.Hear(0.1f)), 0.0f, 0.0001f);
}

WIESEL_TEST(PitchChangesHowLongASoundTakes) {
  Player player("audio_pitch");
  const AssetHandle clip = player.Add("tone.wav", Tone(500.0f, 0.4f, 0.5f));
  const SoundHandle fast = player.audio.Play(clip, {.pitch = 2.0f});
  EXPECT_NEAR(player.audio.GetSoundPitch(fast), 2.0f, 0.0001f);
  player.Hear(0.15f);
  EXPECT_TRUE(player.audio.IsPlaying(fast));
  player.Hear(0.08f);
  EXPECT_TRUE(!player.audio.IsPlaying(fast));

  const SoundHandle slow = player.audio.Play(clip);
  player.audio.SetSoundPitch(slow, 0.5f);
  player.Hear(0.7f);
  EXPECT_TRUE(player.audio.IsPlaying(slow));
  player.Hear(0.15f);
  EXPECT_TRUE(!player.audio.IsPlaying(slow));
}

WIESEL_TEST(ADeadSoundDoesNothing) {
  Player player("audio_dead");
  const AssetHandle clip = player.Add("tone.wav", Tone(500.0f, 0.05f));
  const SoundHandle over = player.audio.Play(clip);
  player.Hear(0.2f);
  const SoundHandle next = player.audio.Play(clip, {.loop = true});
  for (const SoundHandle& dead : {over, SoundHandle(), SoundHandle(999)}) {
    EXPECT_TRUE(!player.audio.IsPlaying(dead));
    player.audio.SetSoundVolume(dead, 0.0f);
    player.audio.SetSoundPitch(dead, 0.1f);
    player.audio.SetSoundPan(dead, 1.0f);
    player.audio.Stop(dead, 1.0f);
    EXPECT_TRUE(player.audio.GetSoundVolume(dead) == 0.0f);
  }
  EXPECT_TRUE(player.audio.IsPlaying(next));
  EXPECT_NEAR(player.audio.GetSoundVolume(next), 1.0f, 0.0001f);
  // What is no sound does not start.
  player.folder.Write("words.wav", "not a sound");
  const AssetHandle words = player.folder.Import("words.wav", AssetType::Audio);
  EXPECT_TRUE(!player.audio.Play(words).IsValid());
  EXPECT_TRUE(!player.audio.Play(AssetHandle()).IsValid());
}

WIESEL_TEST(BusesHaveVolumesOfTheirOwn) {
  Player player("audio_bus");
  const AssetHandle clip = player.Add("tone.wav", Tone(1000.0f, 0.5f, 0.4f));
  auto level = [&](AudioBus bus) {
    const SoundHandle sound = player.audio.Play(clip, {.bus = bus});
    player.Hear(0.1f);
    const float heard = Level(player.Hear(0.1f), 0);
    player.audio.Stop(sound);
    player.Hear(0.1f);
    return heard;
  };
  player.audio.SetSFXVolume(0.5f);
  player.audio.SetMusicVolume(0.25f);
  EXPECT_NEAR(level(AudioBus::Master), 0.4f, 0.002f);
  EXPECT_NEAR(level(AudioBus::SFX), 0.2f, 0.002f);
  EXPECT_NEAR(level(AudioBus::Ambience), 0.2f, 0.002f);
  EXPECT_NEAR(level(AudioBus::Music), 0.1f, 0.002f);
  player.audio.SetMusicLevel(0.5f);
  EXPECT_NEAR(level(AudioBus::Music), 0.05f, 0.002f);
  EXPECT_NEAR(player.audio.GetMusicVolume(), 0.25f, 0.0001f);
  player.audio.SetMasterVolume(0.0f);
  EXPECT_NEAR(level(AudioBus::SFX), 0.0f, 0.0001f);
}

WIESEL_TEST(MusicCrossesOver) {
  Player player("audio_music");
  // One on each side, to tell them apart.
  std::vector<float> left = Tone(1000.0f, 0.3f, 0.5f);
  std::vector<float> right = left;
  for (size_t i = 0; i < left.size(); i += 2) {
    left[i + 1] = 0.0f;
    right[i] = 0.0f;
  }
  const AssetHandle first = player.Add("first.wav", left);
  const AssetHandle second = player.Add("second.wav", right);
  player.audio.PlayMusic(first);
  player.Hear(0.5f);
  EXPECT_NEAR(Level(player.Hear(0.1f), 0), 0.5f, 0.01f);
  player.audio.PlayMusic(second, 1.0f, 1.0f);
  player.Hear(0.45f);
  std::vector<float> heard = player.Hear(0.1f);
  EXPECT_NEAR(Level(heard, 0), 0.25f, 0.02f);
  EXPECT_NEAR(Level(heard, 1), 0.25f, 0.02f);
  player.Hear(0.5f);
  heard = player.Hear(0.1f);
  EXPECT_NEAR(Level(heard, 0), 0.0f, 0.001f);
  EXPECT_NEAR(Level(heard, 1), 0.5f, 0.01f);
  player.audio.StopMusic(0.2f);
  EXPECT_TRUE(!player.audio.IsMusicPlaying());
  player.Hear(0.25f);
  EXPECT_NEAR(Peak(player.Hear(0.1f)), 0.0f, 0.0001f);
}

WIESEL_TEST(TheCutoffMufflesOnlyTheMusic) {
  Player player("audio_cutoff");
  const AssetHandle high = player.Add("high.wav", Tone(8000.0f, 0.5f, 0.4f));
  const AssetHandle low = player.Add("low.wav", Tone(100.0f, 0.5f, 0.4f));
  player.audio.PlayMusic(high);
  player.Hear(0.2f);
  EXPECT_NEAR(Level(player.Hear(0.1f), 0), 0.4f, 0.002f);
  player.audio.SetMusicCutoff(800.0f);
  EXPECT_LT(Step(player.Hear(0.3f)), ToneStep(8000.0f, 0.4f) * 1.05f);
  // Two octaves are 24 dB, and there are more than three.
  EXPECT_LT(Level(player.Hear(0.1f), 0), 0.4f / 90.0f);
  const SoundHandle sound = player.audio.Play(high);
  player.Hear(0.1f);
  EXPECT_NEAR(Level(player.Hear(0.1f), 0), 0.4f, 0.01f);
  player.audio.Stop(sound);
  player.audio.PlayMusic(low);
  player.Hear(0.3f);
  EXPECT_NEAR(Level(player.Hear(0.1f), 0), 0.4f, 0.01f);
  player.audio.SetMusicCutoff(0.0f);
  player.audio.PlayMusic(high);
  player.Hear(0.3f);
  EXPECT_NEAR(Level(player.Hear(0.1f), 0), 0.4f, 0.002f);
}

WIESEL_TEST(AReverbZoneEchoes) {
  Player player("audio_echo");
  const AssetHandle clip = player.Add("tick.wav", Tone(1000.0f, 0.02f, 0.5f));
  player.audio.SetReverb(150.0f, 0.4f, 0.5f);
  player.Hear(0.05f);
  player.audio.Play(clip);
  EXPECT_NEAR(Peak(player.Hear(0.05f)), 0.25f, 0.01f);
  EXPECT_NEAR(Peak(player.Hear(0.09f)), 0.0f, 0.001f);
  EXPECT_NEAR(Peak(player.Hear(0.05f)), 0.25f, 0.01f);
  player.Hear(0.1f);
  EXPECT_NEAR(Peak(player.Hear(0.05f)), 0.1f, 0.01f);
  player.audio.ClearReverb();
  player.Hear(3.0f);
  player.audio.Play(clip);
  EXPECT_NEAR(Peak(player.Hear(0.05f)), 0.5f, 0.01f);
}

WIESEL_TEST(AClipIsReadOnceUntilItsFileChanges) {
  Player player("audio_cache");
  const AssetHandle clip = player.Add("tone.wav", Tone(1000.0f, 0.2f, 0.2f));
  player.audio.Preload(clip);
  player.audio.Play(clip);
  EXPECT_NEAR(Level(std::span<const float>(player.Hear(0.15f)).last(9600), 0),
              0.2f, 0.002f);
  player.Hear(0.2f);

  const std::filesystem::path file = player.folder.root / "tone.wav";
  const auto time = std::filesystem::last_write_time(file);
  player.Add("tone.wav", Tone(1000.0f, 0.2f, 0.4f));
  std::filesystem::last_write_time(file, time);
  player.audio.Play(clip);
  EXPECT_NEAR(Level(std::span<const float>(player.Hear(0.15f)).last(9600), 0),
              0.2f, 0.002f);
  player.Hear(0.2f);
  std::filesystem::last_write_time(file, time + std::chrono::seconds(5));
  player.audio.Play(clip);
  EXPECT_NEAR(Level(std::span<const float>(player.Hear(0.15f)).last(9600), 0),
              0.4f, 0.002f);
}

WIESEL_TEST(ClipsOfOtherRatesAndChannelsPlay) {
  Player player("audio_rates");
  std::vector<float> mono;
  const std::vector<float> stereo = Tone(1000.0f, 0.5f, 0.4f, 44100);
  for (size_t i = 0; i < stereo.size(); i += 2) {
    mono.push_back(stereo[i]);
  }
  const AssetHandle clip = player.Add("mono.wav", mono, 1, 44100);
  const SoundHandle sound = player.audio.Play(clip, {.pan = 0.5f});
  player.Hear(0.2f);
  const std::vector<float> heard = player.Hear(0.1f);
  EXPECT_NEAR(Level(heard, 0), 0.2f, 0.005f);
  EXPECT_NEAR(Level(heard, 1), 0.4f, 0.005f);
  player.Hear(0.15f);
  EXPECT_TRUE(player.audio.IsPlaying(sound));
  player.Hear(0.1f);
  EXPECT_TRUE(!player.audio.IsPlaying(sound));
}

WIESEL_TEST(ALoopHasNoSeam) {
  Player player("audio_loop");
  // A whole number of waves.
  const AssetHandle clip = player.Add("tone.wav", Tone(200.0f, 0.1f, 0.5f));
  const SoundHandle sound = player.audio.Play(clip, {.loop = true});
  player.Hear(0.01f);
  const std::vector<float> heard = player.Hear(2.0f);
  EXPECT_LT(Step(heard), ToneStep(200.0f, 0.5f) * 1.01f);
  EXPECT_NEAR(Level(heard, 0), 0.5f, 0.001f);
  EXPECT_TRUE(player.audio.IsPlaying(sound));
}

WIESEL_TEST(TheRecordingIsAsLongAsTheFrames) {
  ImportFolder folder("audio_record");
  EngineThreads() = std::make_unique<urkern::ThreadPool>(1);
  const std::filesystem::path file = folder.root / "out.wav";
  const std::filesystem::path source = folder.root / "tone.wav";
  {
    const std::vector<float> tone = Tone(1000.0f, 1.0f, 0.5f);
    WavWriter writer;
    EXPECT_TRUE(writer.Open(source, 2, kRate));
    writer.Write(tone.data(), kRate);
  }
  const AssetHandle clip = folder.Import("tone.wav", AssetType::Audio);
  AudioManager audio;
  EXPECT_TRUE(audio.Init({.record_to = file}));
  // Neither a whole number of samples nor of milliseconds.
  constexpr float kDelta = 1.0f / 144.0f;
  for (int i = 0; i < 288; i++) {
    if (i == 144) {
      audio.Play(clip);
    }
    audio.Update(kDelta);
  }
  auto read = [&] {
    std::ifstream in(file, std::ios::binary);
    std::string bytes((std::istreambuf_iterator<char>(in)), {});
    uint32_t data = 0;
    std::memcpy(&data, bytes.data() + 40, 4);
    return std::pair(bytes, data);
  };
  // Killed here the file would already be good, but for the last moments.
  EXPECT_GT(read().second, 6 * kRate * 1.4);
  audio.Shutdown();
  const auto [bytes, data] = read();
  EXPECT_TRUE(bytes.size() == 44 + data);
  EXPECT_NEAR(data / 6.0, 2.0 * kRate, 2.0);
  // Silent for the first half, then the tone.
  float before = 0.0f;
  float after = 0.0f;
  for (size_t i = 0; i < data / 3; i++) {
    int32_t value = 0;
    std::memcpy(reinterpret_cast<char*>(&value) + 1, &bytes[44 + i * 3], 3);
    const float sample = std::abs(static_cast<float>(value) / 2147483648.0f);
    (i < size_t{2} * kRate ? before : after) =
        std::max(i < size_t{2} * kRate ? before : after, sample);
  }
  EXPECT_TRUE(before == 0.0f);
  EXPECT_NEAR(after, 0.5f, 0.001f);
  EngineThreads().reset();
}

WIESEL_TEST(CompactClipsSoundTheSame) {
  Player player("audio_compact/assets");
  player.audio.SetClipMemory(size_t{1} << 20, true);
  const AssetHandle clip =
      player.Add("tone.wav", Tone(1000.0f, 0.3f, 0.4f));
  EXPECT_TRUE(player.audio.Play(clip).IsValid());
  player.Hear(0.1f);
  EXPECT_NEAR(Level(player.Hear(0.1f), 0), 0.4f, 0.002f);
  std::filesystem::remove_all(player.folder.root.parent_path());
}

WIESEL_TEST(AnExportedGameHasItsSounds) {
  Player player("audio_export/assets");
  const std::filesystem::path root = player.folder.root.parent_path();
  const AssetHandle clip =
      player.Add("audio/tone.wav", Tone(1000.0f, 0.3f, 0.4f));
  std::filesystem::create_directories(root / "engine");
  Engine::vfs()->Mount("engine://", root / "engine");
  EXPECT_TRUE(ExportAssets(root / "exported").has_value());
  EngineAssets() = std::make_unique<AssetManager>();
  EngineVfs() = std::make_shared<VirtualFileSystem>();
  GameLoader::MountSearchPaths({"."}, root / "exported");
  GameLoader::ScanAssets();
  EXPECT_TRUE(player.audio.Play(clip).IsValid());
  player.Hear(0.1f);
  EXPECT_NEAR(Level(player.Hear(0.1f), 0), 0.4f, 0.002f);
  std::filesystem::remove_all(root);
}
