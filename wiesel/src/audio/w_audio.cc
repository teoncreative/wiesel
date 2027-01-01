
//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#include <miniaudio.h>

#include "asset/w_asset_manager.h"
#include "audio/w_audio.h"
#include "audio/w_audio_stages.h"
#include "audio/w_wav_writer.h"
#include "util/w_logger.h"
#include "util/w_platform.h"
#include "util/w_vfs.h"
#include "w_engine.h"

#include <urkern/thread_pool.h>

namespace wiesel {

// -- Custom VFS adapter: routes miniaudio file IO through Wiesel VFS --

struct VfsAudioFile {
  VfsFile file;
};

static ma_result ma_vfs_wiesel_open(ma_vfs* pVFS, const char* pFilePath,
                                    ma_uint32 openMode, ma_vfs_file* pFile) {
  (void)pVFS;
  if (openMode & MA_OPEN_MODE_WRITE) {
    return MA_NOT_IMPLEMENTED;
  }

  auto vfs = Engine::vfs();
  if (!vfs) {
    return MA_ERROR;
  }

  std::string path = pFilePath;
  if (!vfs->FileExists(path)) {
    return MA_DOES_NOT_EXIST;
  }

  auto vfs_file = vfs->Open(path);
  if (vfs_file.Size() == 0) {
    return MA_ERROR;
  }

  auto* handle = new VfsAudioFile{std::move(vfs_file)};
  *pFile = (ma_vfs_file)handle;
  return MA_SUCCESS;
}

static ma_result ma_vfs_wiesel_open_w(ma_vfs* pVFS, const wchar_t* pFilePath,
                                      ma_uint32 openMode, ma_vfs_file* pFile) {
  (void)pVFS;
  (void)pFilePath;
  (void)openMode;
  (void)pFile;
  return MA_NOT_IMPLEMENTED;
}

static ma_result ma_vfs_wiesel_close(ma_vfs* pVFS, ma_vfs_file file) {
  (void)pVFS;
  delete static_cast<VfsAudioFile*>(file);
  return MA_SUCCESS;
}

static ma_result ma_vfs_wiesel_read(ma_vfs* pVFS, ma_vfs_file file, void* pDst,
                                    size_t sizeInBytes, size_t* pBytesRead) {
  (void)pVFS;
  auto* f = static_cast<VfsAudioFile*>(file);
  size_t remaining = f->file.Size() - f->file.Tell();
  size_t to_read = std::min(sizeInBytes, remaining);
  if (to_read == 0) {
    if (pBytesRead) {
      *pBytesRead = 0;
    }
    return MA_AT_END;
  }
  f->file.Read(pDst, to_read);
  if (pBytesRead) {
    *pBytesRead = to_read;
  }
  return MA_SUCCESS;
}

static ma_result ma_vfs_wiesel_write(ma_vfs* pVFS, ma_vfs_file file,
                                     const void* pSrc, size_t sizeInBytes,
                                     size_t* pBytesWritten) {
  (void)pVFS;
  (void)file;
  (void)pSrc;
  (void)sizeInBytes;
  if (pBytesWritten) {
    *pBytesWritten = 0;
  }
  return MA_NOT_IMPLEMENTED;
}

static ma_result ma_vfs_wiesel_seek(ma_vfs* pVFS, ma_vfs_file file,
                                    ma_int64 offset, ma_seek_origin origin) {
  (void)pVFS;
  auto* f = static_cast<VfsAudioFile*>(file);
  switch (origin) {
    case ma_seek_origin_start:
      f->file.Seek(static_cast<size_t>(offset));
      break;
    case ma_seek_origin_current:
      f->file.SeekRelative(static_cast<int64_t>(offset));
      break;
    case ma_seek_origin_end:
      f->file.Seek(f->file.Size() + static_cast<size_t>(offset));
      break;
  }
  return MA_SUCCESS;
}

static ma_result ma_vfs_wiesel_tell(ma_vfs* pVFS, ma_vfs_file file,
                                    ma_int64* pCursor) {
  (void)pVFS;
  auto* f = static_cast<VfsAudioFile*>(file);
  *pCursor = static_cast<ma_int64>(f->file.Tell());
  return MA_SUCCESS;
}

static ma_result ma_vfs_wiesel_info(ma_vfs* pVFS, ma_vfs_file file,
                                    ma_file_info* pInfo) {
  (void)pVFS;
  auto* f = static_cast<VfsAudioFile*>(file);
  pInfo->sizeInBytes = f->file.Size();
  return MA_SUCCESS;
}

struct WieselVfs {
  ma_vfs_callbacks cb;
};

static WieselVfs g_wiesel_vfs = {{
    ma_vfs_wiesel_open,
    ma_vfs_wiesel_open_w,
    ma_vfs_wiesel_close,
    ma_vfs_wiesel_read,
    ma_vfs_wiesel_write,
    ma_vfs_wiesel_seek,
    ma_vfs_wiesel_tell,
    ma_vfs_wiesel_info,
}};

// -- Clips --

// Longer clips are not worth their memory.
static constexpr uint64_t kLongestDecodedSeconds = 10;
// A clip in memory, at the sample rate of the engine.
struct DecodedClip {
  // Held by whoever decodes it. If that is another thread, Play waits for it.
  // If no thread has got to it yet, Play does it itself.
  std::mutex mutex;
  bool ready = false;

  // Only one of them has any, none when it is too long or no sound.
  std::vector<float> samples;
  std::vector<int16_t> compact_samples;
  uint32_t channels = 0;
  bool is_long = false;
  std::atomic<size_t> bytes = 0;

  bool IsEmpty() const { return samples.empty() && compact_samples.empty(); }
  uint64_t Frames() const {
    return std::max(samples.size(), compact_samples.size()) / channels;
  }
};

// How clips are decoded.
struct ClipFormat {
  uint32_t sample_rate = 0;
  bool even_long_ones = false;
  bool compact = false;  // 16 bits instead of floats
};

static void ReadClip(DecodedClip& clip, const std::string& path,
                     const ClipFormat& format) {
  VfsFile file = Engine::vfs()->Open(path);
  // Floats, since miniaudio loses the end of clips in any other format.
  ma_decoder_config config =
      ma_decoder_config_init(ma_format_f32, 0, format.sample_rate);
  ma_decoder decoder;
  if (!file || ma_decoder_init_memory(file.Data(), file.Size(), &config,
                                      &decoder) != MA_SUCCESS) {
    LOG_ERROR("Failed to load sound '{}'", path);
    return;
  }
  clip.channels = decoder.outputChannels;

  ma_uint64 length = 0;
  ma_decoder_get_length_in_pcm_frames(&decoder, &length);
  if (length > kLongestDecodedSeconds * format.sample_rate &&
      !format.even_long_ones) {
    clip.is_long = true;
  } else {
    clip.samples.reserve(length * clip.channels);
    constexpr ma_uint64 kFrames = 4096;
    std::vector<float> part(kFrames * clip.channels);
    ma_uint64 frames = 0;
    do {
      ma_decoder_read_pcm_frames(&decoder, part.data(), kFrames, &frames);
      clip.samples.insert(clip.samples.end(), part.begin(),
                          part.begin() + static_cast<ptrdiff_t>(
                                             frames * clip.channels));
    } while (frames == kFrames);
  }
  ma_decoder_uninit(&decoder);
  if (format.compact) {
    clip.compact_samples.resize(clip.samples.size());
    ma_pcm_f32_to_s16(clip.compact_samples.data(), clip.samples.data(),
                      clip.samples.size(), ma_dither_mode_triangle);
    std::vector<float>().swap(clip.samples);
  }
  clip.bytes = clip.samples.size() * sizeof(float) +
               clip.compact_samples.size() * sizeof(int16_t);
}

static void DecodeClip(DecodedClip& clip, const std::string& path,
                       const ClipFormat& format) {
  std::scoped_lock lock(clip.mutex);
  if (!clip.ready) {
    ReadClip(clip, path, format);
    clip.ready = true;
  }
}

// The file of a clip. Empty when `clip` is not set or not a sound.
static std::string FindClipFile(const AssetHandle& clip) {
  if (!clip.IsValid()) {
    return "";
  }
  const AssetMetadata* meta = Engine::asset_manager().GetMetadata(clip);
  if (!meta || meta->type != AssetType::Audio) {
    LOG_ERROR("No sound with the handle {}", clip.ToString());
    return "";
  }
  return meta->virtual_source_path;
}

// When the file was changed, to notice a new one while a game is made. Nothing
// for a file in an archive.
static std::filesystem::file_time_type FindClipTime(const std::string& path) {
  std::error_code error;
  if (auto physical = Engine::vfs()->GetPhysicalPath(path)) {
    return std::filesystem::last_write_time(*physical, error);
  }
  return {};
}

// -- Mix --

// Puts a stage of the mix into the graph of miniaudio. With `kKeepsRunning` it
// goes on when nothing comes in, for buses, whose stages remember something.
template <class Stage, bool kKeepsRunning>
class StageNode {
 public:
  StageNode() = default;
  ~StageNode() {
    if (stage_) {
      ma_node_uninit(&node_, nullptr);
    }
  }

  StageNode(const StageNode&) = delete;
  StageNode& operator=(const StageNode&) = delete;

  template <class Channels>
  bool Init(ma_engine* engine, const Channels& channels, ma_node* output) {
    static const ma_node_vtable kTable = {
        Process, nullptr, 1, 1,
        kKeepsRunning ? MA_NODE_FLAG_CONTINUOUS_PROCESSING : 0u};
    const ma_uint32 count = ma_engine_get_channels(engine);
    ma_node_config config = ma_node_config_init();
    config.vtable = &kTable;
    config.pInputChannels = &count;
    config.pOutputChannels = &count;
    node_.owner = this;
    stage_.emplace(channels, ma_engine_get_sample_rate(engine));
    if (ma_node_init(ma_engine_get_node_graph(engine), &config, nullptr,
                     &node_) != MA_SUCCESS) {
      stage_.reset();
      return false;
    }
    return ma_node_attach_output_bus(&node_, 0, output, 0) == MA_SUCCESS;
  }

  ma_node* Node() { return &node_; }
  Stage* operator->() { return &*stage_; }
  const Stage* operator->() const { return &*stage_; }

 private:
  // miniaudio wants its own part first.
  struct Base {
    ma_node_base base;
    StageNode* owner;
  };

  static void Process(ma_node* node, const float** in, ma_uint32* frames_in,
                      float** out, ma_uint32* frames_out) {
    const ma_uint32 frames = std::min(*frames_in, *frames_out);
    static_cast<Base*>(node)->owner->stage_->Process(in[0], out[0], frames);
    *frames_in = frames;
    *frames_out = frames;
  }

  Base node_{};
  std::optional<Stage> stage_;
};

static std::vector<GainStage::Side> FindSides(uint32_t channels) {
  std::vector<ma_channel> map(channels);
  ma_channel_map_init_standard(ma_standard_channel_map_default, map.data(),
                               map.size(), channels);
  std::vector<GainStage::Side> sides;
  for (const ma_channel channel : map) {
    switch (channel) {
      case MA_CHANNEL_FRONT_LEFT:
      case MA_CHANNEL_FRONT_LEFT_CENTER:
      case MA_CHANNEL_SIDE_LEFT:
      case MA_CHANNEL_BACK_LEFT:
        sides.push_back(GainStage::Side::Left);
        break;
      case MA_CHANNEL_FRONT_RIGHT:
      case MA_CHANNEL_FRONT_RIGHT_CENTER:
      case MA_CHANNEL_SIDE_RIGHT:
      case MA_CHANNEL_BACK_RIGHT:
        sides.push_back(GainStage::Side::Right);
        break;
      default:
        sides.push_back(GainStage::Side::Middle);
    }
  }
  return sides;
}

// A sound that is playing. It never moves, since the mixing thread uses it.
struct Voice {
  ~Voice() {
    if (has_sound) {
      ma_sound_uninit(&sound);
    }
  }

  uint64_t id = 0;
  float volume = 1.0f;
  float pitch = 1.0f;
  float pan = 0.0f;
  bool stopping = false;

  std::shared_ptr<DecodedClip> clip;
  ma_audio_buffer_ref samples{};
  // Goes before the sound, which plays into it, and so is gone after it.
  StageNode<GainStage, false> gain;
  ma_sound sound{};
  bool has_sound = false;

  bool IsOver() const {
    return ma_sound_at_end(&sound) || (stopping && gain->IsSilent());
  }
};

struct ContextDeleter {
  void operator()(ma_context* context) const {
    ma_context_uninit(context);
    delete context;
  }
};

// Sound the way games on a phone have it: the switch at its side turns it off
// and the music of another app goes on. miniaudio would ask for the microphone.
static ma_context* CreatePhoneContext() {
  ma_context_config config = ma_context_config_init();
  config.coreaudio.sessionCategory = ma_ios_session_category_ambient;
  ma_context* context = new ma_context();
  if (ma_context_init(nullptr, 0, &config, context) != MA_SUCCESS) {
    LOG_ERROR("Failed to set up the sound of the phone");
    delete context;
    return nullptr;
  }
  return context;
}

struct AudioManager::Impl {
  // Only on a phone, others get one from the engine.
  std::unique_ptr<ma_context, ContextDeleter> context;
  ma_engine engine{};
  bool initialized = false;
  bool has_device = false;
  std::vector<GainStage::Side> sides;

  float master_volume = 1.0f;
  float sfx_volume = 1.0f;
  float music_volume = 1.0f;
  float music_level = 1.0f;
  float music_cutoff = 0.0f;

  // See AudioManager::SetClipMemory.
  size_t clip_memory = size_t{256} << 20;
  bool compact_clips = false;

  // From the last to the first, as each plays into the one above it.
  struct Mix {
    StageNode<Limiter, true> limiter;
    StageNode<Echo, true> echo;
    StageNode<GainStage, true> master;
    StageNode<GainStage, true> sfx;
    StageNode<GainStage, true> ambience;
    StageNode<LowPass, true> music_filter;
    StageNode<GainStage, true> music;
  };
  std::unique_ptr<Mix> mix;

  uint64_t next_id = 1;
  std::vector<std::unique_ptr<Voice>> voices;
  SoundHandle current_music;

  struct CachedClip {
    std::shared_ptr<DecodedClip> clip;
    std::filesystem::file_time_type time;
    uint64_t last_use = 0;
  };
  std::unordered_map<AssetHandle, CachedClip> clips;
  uint64_t clip_uses = 0;

  WavWriter recording;
  // Frames that are due but not mixed yet.
  double frames_due = 0.0;
  std::vector<float> recorded;

  bool BuildMix() {
    mix = std::make_unique<Mix>();
    const ma_uint32 channels = ma_engine_get_channels(&engine);
    if (!mix->limiter.Init(&engine, channels,
                           ma_engine_get_endpoint(&engine)) ||
        !mix->echo.Init(&engine, channels, mix->limiter.Node()) ||
        !mix->master.Init(&engine, sides, mix->echo.Node()) ||
        !mix->sfx.Init(&engine, sides, mix->master.Node()) ||
        !mix->ambience.Init(&engine, sides, mix->sfx.Node()) ||
        !mix->music_filter.Init(&engine, channels, mix->master.Node()) ||
        !mix->music.Init(&engine, sides, mix->music_filter.Node())) {
      return false;
    }
    return true;
  }

  void ApplyVolumes() {
    if (!initialized) {
      return;
    }
    mix->master->SetVolume(master_volume);
    mix->sfx->SetVolume(sfx_volume);
    mix->music->SetVolume(music_volume * music_level);
    mix->music_filter->SetCutoff(music_cutoff);
  }

  ma_node* FindBus(AudioBus bus) const {
    switch (bus) {
      case AudioBus::SFX:
        return mix->sfx.Node();
      case AudioBus::Music:
        return mix->music.Node();
      case AudioBus::Ambience:
        return mix->ambience.Node();
      default:
        return mix->master.Node();
    }
  }

  Voice* FindVoice(SoundHandle handle) const {
    if (!handle.IsValid()) {
      return nullptr;
    }
    for (const auto& voice : voices) {
      if (voice->id == handle.Id()) {
        const bool alive = !voice->stopping && !voice->IsOver();
        return alive ? voice.get() : nullptr;
      }
    }
    return nullptr;
  }

  // Lets go of the clips nobody has used for the longest time.
  void TrimClips() {
    size_t bytes = 0;
    for (const auto& [handle, cached] : clips) {
      bytes += cached.clip->bytes;
    }
    while (bytes > clip_memory) {
      auto oldest = clips.end();
      for (auto it = clips.begin(); it != clips.end(); ++it) {
        if (it->second.clip.use_count() == 1 &&
            (oldest == clips.end() ||
             it->second.last_use < oldest->second.last_use)) {
          oldest = it;
        }
      }
      if (oldest == clips.end()) {
        return;
      }
      bytes -= oldest->second.clip->bytes;
      clips.erase(oldest);
    }
  }

  // The clip to decode or already decoded, made when it is new or its file has
  // changed.
  std::shared_ptr<DecodedClip> FindClip(const AssetHandle& handle,
                                        const std::string& path) {
    const std::filesystem::file_time_type time = FindClipTime(path);
    auto it = clips.find(handle);
    if (it == clips.end() || it->second.time != time) {
      TrimClips();
      it = clips
               .insert_or_assign(
                   handle, CachedClip{std::make_shared<DecodedClip>(), time})
               .first;
    }
    it->second.last_use = ++clip_uses;
    return it->second.clip;
  }

  ClipFormat FindClipFormat() const {
    // Without a device the mix does not wait for a stream to be read.
    return {.sample_rate = ma_engine_get_sample_rate(&engine),
            .even_long_ones = !has_device,
            .compact = compact_clips};
  }

  bool OpenSound(Voice& voice, const AssetHandle& clip,
                 const std::string& path, bool loop) {
    ma_sound_config config = ma_sound_config_init_2(&engine);
    config.pInitialAttachment = voice.gain.Node();
    config.flags = loop ? MA_SOUND_FLAG_LOOPING : 0;
    voice.clip = FindClip(clip, path);
    DecodeClip(*voice.clip, path, FindClipFormat());
    if (voice.clip->is_long) {
      config.pFilePath = path.c_str();
      config.flags |= MA_SOUND_FLAG_STREAM;
    } else if (voice.clip->IsEmpty()) {
      return false;
    } else {
      const DecodedClip& decoded = *voice.clip;
      const bool is_compact = !decoded.compact_samples.empty();
      ma_audio_buffer_ref_init(
          is_compact ? ma_format_s16 : ma_format_f32, decoded.channels,
          is_compact ? static_cast<const void*>(decoded.compact_samples.data())
                     : decoded.samples.data(),
          decoded.Frames(), &voice.samples);
      config.pDataSource = &voice.samples;
    }
    if (ma_sound_init_ex(&engine, &config, &voice.sound) != MA_SUCCESS) {
      LOG_ERROR("Failed to play sound '{}'", path);
      return false;
    }
    voice.has_sound = true;
    return true;
  }

  void Record(float delta_time) {
    frames_due += static_cast<double>(delta_time) *
                  ma_engine_get_sample_rate(&engine);
    const auto frames = static_cast<uint32_t>(frames_due);
    frames_due -= frames;
    recorded.resize(static_cast<size_t>(frames) *
                    ma_engine_get_channels(&engine));
    ma_engine_read_pcm_frames(&engine, recorded.data(), frames, nullptr);
    recording.Write(recorded.data(), frames);
  }
};

// -- AudioManager implementation --

AudioManager::AudioManager() : impl_(std::make_unique<Impl>()) {}

AudioManager::~AudioManager() {
  Shutdown();
}

bool AudioManager::Init(const AudioConfig& config) {
  ma_engine_config engine_config = ma_engine_config_init();
  engine_config.pResourceManagerVFS = &g_wiesel_vfs;
  engine_config.listenerCount = 1;
  impl_->has_device = config.device && config.record_to.empty();
  if (!impl_->has_device) {
    engine_config.noDevice = MA_TRUE;
    engine_config.channels = 2;
    engine_config.sampleRate = 48000;
  } else if (kIsPhone) {
    impl_->context.reset(CreatePhoneContext());
    engine_config.pContext = impl_->context.get();
  }

  ma_result result = ma_engine_init(&engine_config, &impl_->engine);
  if (result != MA_SUCCESS) {
    LOG_ERROR("Failed to initialize audio engine: {}", (int)result);
    return false;
  }
  impl_->sides = FindSides(ma_engine_get_channels(&impl_->engine));
  if (!impl_->BuildMix()) {
    LOG_ERROR("Failed to build the audio mix");
    impl_->mix.reset();
    ma_engine_uninit(&impl_->engine);
    return false;
  }
  impl_->initialized = true;
  impl_->ApplyVolumes();
  if (!config.record_to.empty()) {
    if (!impl_->recording.Open(config.record_to, 2, GetSampleRate())) {
      LOG_ERROR("Cannot record the sound to {}", config.record_to.string());
    } else {
      LOG_INFO("Recording the sound to {}", config.record_to.string());
    }
  }
  LOG_INFO("Audio engine initialized");
  return true;
}

void AudioManager::Shutdown() {
  if (!impl_ || !impl_->initialized) {
    return;
  }

  StopAll();
  impl_->recording.Close();
  impl_->mix.reset();
  ma_engine_uninit(&impl_->engine);
  impl_->context.reset();
  impl_->clips.clear();
  impl_->initialized = false;
  LOG_INFO("Audio engine shut down");
}

void AudioManager::PlaySound(const AssetHandle& clip, AudioBus bus,
                             float volume) {
  SoundParams params;
  params.bus = bus;
  params.volume = volume;
  Play(clip, params);
}

void AudioManager::PlaySoundAt(const AssetHandle& clip,
                               const glm::vec3& position, AudioBus bus,
                               float volume, float min_distance,
                               float max_distance, float pitch) {
  SoundParams params;
  params.bus = bus;
  params.volume = volume;
  params.pitch = pitch;
  params.spatial_blend = 1.0f;
  params.position = position;
  params.min_distance = min_distance;
  params.max_distance = max_distance;
  Play(clip, params);
}

void AudioManager::Preload(const AssetHandle& clip) {
  if (!impl_->initialized) {
    return;
  }
  const std::string path = FindClipFile(clip);
  if (path.empty()) {
    return;
  }
  std::shared_ptr<DecodedClip> decoded = impl_->FindClip(clip, path);
  if (decoded->bytes > 0) {
    return;
  }
  Engine::thread_pool().Submit([decoded = std::move(decoded), path,
                                format = impl_->FindClipFormat()] {
    DecodeClip(*decoded, path, format);
  });
}

// Zero or less would never get to the end.
static float LimitPitch(float pitch) {
  return std::max(pitch, 0.01f);
}

SoundHandle AudioManager::Play(const AssetHandle& clip,
                               const SoundParams& params) {
  if (!impl_->initialized) {
    return {};
  }
  const std::string path = FindClipFile(clip);
  if (path.empty()) {
    return {};
  }

  auto voice = std::make_unique<Voice>();
  if (!voice->gain.Init(&impl_->engine, impl_->sides,
                        impl_->FindBus(params.bus)) ||
      !impl_->OpenSound(*voice, clip, path, params.loop)) {
    return {};
  }
  voice->id = impl_->next_id++;
  voice->volume = params.volume;
  voice->pitch = LimitPitch(params.pitch);
  voice->pan = std::clamp(params.pan, -1.0f, 1.0f);

  voice->gain->SetVolume(voice->volume);
  voice->gain->SetPan(voice->pan);
  if (params.fade_in > 0.0f) {
    voice->gain->FadeIn(params.fade_in);
  }

  ma_sound* sound = &voice->sound;
  ma_sound_set_pitch(sound, voice->pitch);
  // Spatialization
  if (params.spatial_blend > 0.0f) {
    ma_sound_set_spatialization_enabled(sound, MA_TRUE);
    ma_sound_set_position(sound, params.position.x, params.position.y,
                          params.position.z);
    ma_sound_set_min_distance(sound, params.min_distance);
    ma_sound_set_max_distance(sound, params.max_distance);
    // Blend: for partial spatial_blend we scale the min gain
    // At spatial_blend=0 the sound is full volume everywhere (2D),
    // at spatial_blend=1 it follows distance attenuation normally.
    ma_sound_set_min_gain(sound, 1.0f - params.spatial_blend);
  } else {
    ma_sound_set_spatialization_enabled(sound, MA_FALSE);
  }
  ma_sound_start(sound);

  impl_->voices.push_back(std::move(voice));
  return SoundHandle(impl_->voices.back()->id);
}

void AudioManager::Stop(SoundHandle handle, float fade) {
  if (Voice* voice = impl_->FindVoice(handle)) {
    voice->gain->FadeOut(fade);
    voice->stopping = true;
  }
}

void AudioManager::StopAll() {
  impl_->voices.clear();
  impl_->current_music = {};
  SetMusicLevel(1.0f);
  SetMusicCutoff(0.0f);
}

bool AudioManager::IsPlaying(SoundHandle handle) const {
  return impl_->FindVoice(handle) != nullptr;
}

void AudioManager::SetSoundPosition(SoundHandle handle,
                                    const glm::vec3& position) {
  if (Voice* voice = impl_->FindVoice(handle)) {
    ma_sound_set_position(&voice->sound, position.x, position.y, position.z);
  }
}

void AudioManager::SetSoundVolume(SoundHandle handle, float volume) {
  if (Voice* voice = impl_->FindVoice(handle)) {
    voice->volume = volume;
    voice->gain->SetVolume(volume);
  }
}

void AudioManager::SetSoundPitch(SoundHandle handle, float pitch) {
  if (Voice* voice = impl_->FindVoice(handle)) {
    voice->pitch = LimitPitch(pitch);
    ma_sound_set_pitch(&voice->sound, voice->pitch);
  }
}

void AudioManager::SetSoundPan(SoundHandle handle, float pan) {
  if (Voice* voice = impl_->FindVoice(handle)) {
    voice->pan = std::clamp(pan, -1.0f, 1.0f);
    voice->gain->SetPan(voice->pan);
  }
}

float AudioManager::GetSoundVolume(SoundHandle handle) const {
  const Voice* voice = impl_->FindVoice(handle);
  return voice ? voice->volume : 0.0f;
}

float AudioManager::GetSoundPitch(SoundHandle handle) const {
  const Voice* voice = impl_->FindVoice(handle);
  return voice ? voice->pitch : 0.0f;
}

float AudioManager::GetSoundPan(SoundHandle handle) const {
  const Voice* voice = impl_->FindVoice(handle);
  return voice ? voice->pan : 0.0f;
}

void AudioManager::PlayMusic(const AssetHandle& clip, float volume,
                             float fade) {
  if (!clip.IsValid()) {
    return;
  }
  StopMusic(fade);
  SoundParams params;
  params.bus = AudioBus::Music;
  params.volume = volume;
  params.loop = true;
  params.fade_in = fade;
  impl_->current_music = Play(clip, params);
}

void AudioManager::StopMusic(float fade) {
  Stop(impl_->current_music, fade);
  impl_->current_music = {};
}

bool AudioManager::IsMusicPlaying() const {
  return IsPlaying(impl_->current_music);
}

void AudioManager::SetMusicLevel(float level) {
  impl_->music_level = std::clamp(level, 0.0f, 1.0f);
  impl_->ApplyVolumes();
}

float AudioManager::GetMusicLevel() const {
  return impl_->music_level;
}

void AudioManager::SetMusicCutoff(float hz) {
  impl_->music_cutoff = std::max(hz, 0.0f);
  impl_->ApplyVolumes();
}

float AudioManager::GetMusicCutoff() const {
  return impl_->music_cutoff;
}

void AudioManager::SetMasterVolume(float volume) {
  impl_->master_volume = std::clamp(volume, 0.0f, 1.0f);
  impl_->ApplyVolumes();
}

void AudioManager::SetSFXVolume(float volume) {
  impl_->sfx_volume = std::clamp(volume, 0.0f, 1.0f);
  impl_->ApplyVolumes();
}

void AudioManager::SetMusicVolume(float volume) {
  impl_->music_volume = std::clamp(volume, 0.0f, 1.0f);
  impl_->ApplyVolumes();
}

float AudioManager::GetMasterVolume() const {
  return impl_->master_volume;
}

float AudioManager::GetSFXVolume() const {
  return impl_->sfx_volume;
}

float AudioManager::GetMusicVolume() const {
  return impl_->music_volume;
}

void AudioManager::SetListenerPosition(const glm::vec3& position) {
  if (!impl_->initialized) {
    return;
  }
  ma_engine_listener_set_position(&impl_->engine, 0, position.x, position.y,
                                  position.z);
}

void AudioManager::SetListenerDirection(const glm::vec3& forward,
                                        const glm::vec3& up) {
  if (!impl_->initialized) {
    return;
  }
  ma_engine_listener_set_direction(&impl_->engine, 0, forward.x, forward.y,
                                   forward.z);
  ma_engine_listener_set_world_up(&impl_->engine, 0, up.x, up.y, up.z);
}

void AudioManager::SetReverb(float delay_ms, float decay, float wet) {
  if (impl_->initialized) {
    impl_->mix->echo->Set(delay_ms / 1000.0f, decay, wet);
  }
}

void AudioManager::ClearReverb() {
  if (impl_->initialized) {
    impl_->mix->echo->Clear();
  }
}

void AudioManager::SetClipMemory(size_t bytes, bool compact) {
  impl_->clip_memory = bytes;
  impl_->compact_clips = compact;
}

void AudioManager::SetSuspended(bool suspended) {
  // Without a device nothing plays by itself.
  if (!impl_->initialized || !impl_->has_device) {
    return;
  }
  const ma_result result = suspended ? ma_engine_stop(&impl_->engine)
                                     : ma_engine_start(&impl_->engine);
  if (result != MA_SUCCESS) {
    LOG_ERROR("Failed to {} the sound: {}", suspended ? "pause" : "resume",
              static_cast<int>(result));
  }
}

void AudioManager::Update(float delta_time) {
  if (!impl_->initialized) {
    return;
  }
  std::erase_if(impl_->voices,
                [](const auto& voice) { return voice->IsOver(); });
  if (impl_->recording.IsOpen()) {
    impl_->Record(delta_time);
  }
}

void AudioManager::ReadMix(std::span<float> samples) {
  if (impl_->initialized && !impl_->has_device) {
    ma_engine_read_pcm_frames(&impl_->engine, samples.data(),
                              samples.size() / 2, nullptr);
  }
}

uint32_t AudioManager::GetSampleRate() const {
  return impl_->initialized ? ma_engine_get_sample_rate(&impl_->engine) : 0;
}

}  // namespace wiesel
