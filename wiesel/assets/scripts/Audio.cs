namespace WieselEngine
{
    public enum AudioBus : int
    {
        Master = 0,
        SFX = 1,
        Music = 2,
        /// <summary>What a place sounds like. Follows the volume of SFX.</summary>
        Ambience = 3
    }

    /// <summary>
    /// A sound that was started with <see cref="Audio.Start"/>. Keep it for
    /// as long as you like: once the sound is over, or if it never started,
    /// everything here does nothing.
    /// </summary>
    public struct AudioVoice
    {
        internal ulong Id;

        /// <summary>False once the sound is over or was told to stop.</summary>
        public bool IsPlaying
        {
            get { return Internals.Audio_IsVoicePlaying(Id); }
        }

        public float Volume
        {
            get { return Internals.Audio_GetVoiceVolume(Id); }
            set { Internals.Audio_SetVoiceVolume(Id, value); }
        }

        /// <summary>1 as recorded, 2 an octave up and twice as fast.</summary>
        public float Pitch
        {
            get { return Internals.Audio_GetVoicePitch(Id); }
            set { Internals.Audio_SetVoicePitch(Id, value); }
        }

        /// <summary>From -1, only left, to 1, only right.</summary>
        public float Pan
        {
            get { return Internals.Audio_GetVoicePan(Id); }
            set { Internals.Audio_SetVoicePan(Id, value); }
        }

        /// <param name="fadeOut">In seconds.</param>
        public void Stop(float fadeOut = 0.0f)
        {
            Internals.Audio_StopVoice(Id, fadeOut);
        }
    }

    public class Audio
    {
        /// <summary>
        /// Plays a sound that needs no care afterwards.
        /// </summary>
        /// <param name="pitch">1 as recorded, 2 an octave up and twice as fast.</param>
        /// <param name="pan">From -1, only left, to 1, only right.</param>
        public static void Play(AudioClip clip, AudioBus bus = AudioBus.SFX, float volume = 1.0f,
                                float pitch = 1.0f, float pan = 0.0f)
        {
            Start(clip, bus, volume, pitch, pan);
        }

        /// <summary>
        /// Plays a sound and returns it, to change or stop it later. A loop
        /// goes on until you stop it, also into the next scene.
        /// </summary>
        /// <param name="fadeIn">In seconds.</param>
        public static AudioVoice Start(AudioClip clip, AudioBus bus = AudioBus.SFX, float volume = 1.0f,
                                       float pitch = 1.0f, float pan = 0.0f, bool loop = false,
                                       float fadeIn = 0.0f)
        {
            if (clip == null || !clip.IsValid()) return new AudioVoice();
            return new AudioVoice
            {
                Id = Internals.Audio_StartClip(clip.Handle, (int)bus, volume, pitch, pan, loop, fadeIn)
            };
        }

        // Fire-and-forget 3D
        public static void PlayAt(AudioClip clip, Vector3f position,
                                    AudioBus bus = AudioBus.SFX, float volume = 1.0f,
                                    float minDistance = 1.0f, float maxDistance = 100.0f,
                                    float pitch = 1.0f)
        {
            if (clip == null || !clip.IsValid()) return;
            Internals.Audio_PlayAtClip(clip.Handle, position.X, position.Y, position.Z,
                                        (int)bus, volume, minDistance, maxDistance, pitch);
        }

        /// <summary>
        /// Decodes a clip in the background, so that playing it for the first
        /// time costs no more than later.
        /// </summary>
        public static void Preload(AudioClip clip)
        {
            if (clip == null || !clip.IsValid()) return;
            Internals.Audio_PreloadClip(clip.Handle);
        }

        /// <summary>Loops a clip as the music, in place of the one before.</summary>
        /// <param name="fade">Seconds in which one goes over into the other.</param>
        public static void PlayMusic(AudioClip clip, float volume = 1.0f, float fade = 0.0f)
        {
            if (clip == null || !clip.IsValid()) return;
            Internals.Audio_PlayMusicClip(clip.Handle, volume, fade);
        }

        /// <param name="fade">In seconds.</param>
        public static void StopMusic(float fade = 0.0f)
        {
            Internals.Audio_StopMusic(fade);
        }

        /// <summary>
        /// How loud the game wants its music right now, from 0 to 1, on top
        /// of what the player chose.
        /// </summary>
        public static float MusicLevel
        {
            get { return Internals.Audio_GetMusicLevel(); }
            set { Internals.Audio_SetMusicLevel(value); }
        }

        /// <summary>
        /// Muffles the music by taking away what is above, in Hz. 0 is off.
        /// </summary>
        public static float MusicCutoff
        {
            get { return Internals.Audio_GetMusicCutoff(); }
            set { Internals.Audio_SetMusicCutoff(value); }
        }

        // Volume
        public static float MasterVolume
        {
            get { return Internals.Audio_GetMasterVolume(); }
            set { Internals.Audio_SetMasterVolume(value); }
        }

        public static float SFXVolume
        {
            get { return Internals.Audio_GetSFXVolume(); }
            set { Internals.Audio_SetSFXVolume(value); }
        }

        public static float MusicVolume
        {
            get { return Internals.Audio_GetMusicVolume(); }
            set { Internals.Audio_SetMusicVolume(value); }
        }
    }
}
