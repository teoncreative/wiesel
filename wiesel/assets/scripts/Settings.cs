namespace WieselEngine
{
    public enum AntiAliasingMode { None = 0, FXAA = 1, TAA = 2 }

    /// <summary>Fullscreen covers the screen at its own resolution.</summary>
    public enum WindowMode { Windowed = 0, Fullscreen = 1 }

    public enum FogQuality { Off = 0, Low = 1, High = 2 }

    public enum QualityPreset { Low = 0, Medium = 1, High = 2, Ultra = 3 }

    /// <summary>
    /// Static API for reading and writing engine settings at runtime.
    /// </summary>
    public static class Settings
    {
        // -- Presets --

        /// <summary>
        /// Sets every setting that trades looks for speed: RenderScale,
        /// LodPixelError, TextureQuality, CharacterTextureQuality, Shadows,
        /// ShadowQuality, RTShadows, AnisotropicFiltering, AAMode, SSAO,
        /// Reflections, ParticleLights, Fog.
        /// All of them can be changed afterwards.
        /// </summary>
        public static void ApplyPreset(QualityPreset preset)
        {
            Internals.Settings_ApplyPreset((int)preset);
        }

        /// <summary>A guess for this machine, from its graphics card.</summary>
        public static QualityPreset RecommendedPreset
        {
            get { return (QualityPreset)Internals.Settings_GetRecommendedPreset(); }
        }

        // -- Display --

        /// <summary>Does nothing in the editor.</summary>
        public static WindowMode WindowMode
        {
            get { return (WindowMode)Internals.Settings_GetWindowMode(); }
            set { Internals.Settings_SetWindowMode((int)value); }
        }

        /// <summary>Most frames per second, 0 is no limit.</summary>
        public static int FrameLimit
        {
            get { return Internals.Settings_GetFrameLimit(); }
            set { Internals.Settings_SetFrameLimit(value); }
        }

        /// <summary>
        /// Size of the scene relative to the screen, from 0.25 to 2. The UI
        /// stays sharp.
        /// </summary>
        public static float RenderScale
        {
            get { return Internals.Settings_GetRenderScale(); }
            set { Internals.Settings_SetRenderScale(value); }
        }

        // -- Graphics --

        public static bool VSync
        {
            get { return Internals.Settings_GetVSync(); }
            set { Internals.Settings_SetVSync(value); }
        }

        public static bool SSAO
        {
            get { return Internals.Settings_GetSSAO(); }
            set { Internals.Settings_SetSSAO(value); }
        }

        /// <summary>Smooth surfaces mirror what is on the screen.</summary>
        public static bool Reflections
        {
            get { return Internals.Settings_GetReflections(); }
            set { Internals.Settings_SetReflections(value); }
        }

        /// <summary>Effects light up what is around them.</summary>
        public static bool ParticleLights
        {
            get { return Internals.Settings_GetParticleLights(); }
            set { Internals.Settings_SetParticleLights(value); }
        }

        /// <summary>Fog in the air, for scenes that have any.</summary>
        public static FogQuality Fog
        {
            get { return (FogQuality)Internals.Settings_GetFog(); }
            set { Internals.Settings_SetFog((int)value); }
        }

        public static bool Bloom
        {
            get { return Internals.Settings_GetBloom(); }
            set { Internals.Settings_SetBloom(value); }
        }

        public static float BloomIntensity
        {
            get { return Internals.Settings_GetBloomIntensity(); }
            set { Internals.Settings_SetBloomIntensity(value); }
        }

        public static bool MotionBlur
        {
            get { return Internals.Settings_GetMotionBlur(); }
            set { Internals.Settings_SetMotionBlur(value); }
        }

        public static float MotionBlurStrength
        {
            get { return Internals.Settings_GetMotionBlurStrength(); }
            set { Internals.Settings_SetMotionBlurStrength(value); }
        }

        public static bool Shadows
        {
            get { return Internals.Settings_GetShadows(); }
            set { Internals.Settings_SetShadows(value); }
        }

        public static bool RTShadows
        {
            get { return Internals.Settings_GetRTShadows(); }
            set { Internals.Settings_SetRTShadows(value); }
        }

        public static bool IsRTSupported
        {
            get { return Internals.Settings_IsRTSupported(); }
        }

        /// <summary>
        /// The game runs on a phone or tablet: always over the whole screen, and
        /// on a battery. The console command mobile pretends it on a computer.
        /// </summary>
        public static bool IsMobile
        {
            get { return Internals.Settings_IsMobile(); }
        }

        public static AntiAliasingMode AAMode
        {
            get { return (AntiAliasingMode)Internals.Settings_GetAAMode(); }
            set { Internals.Settings_SetAAMode((int)value); }
        }

        // -- Quality --

        /// <summary>Shadow quality: 0=Low(512), 1=Medium(1024), 2=High(2048), 3=Ultra(4096)</summary>
        public static int ShadowQuality
        {
            get { return Internals.Settings_GetShadowQuality(); }
            set { Internals.Settings_SetShadowQuality(value); }
        }

        /// <summary>Anisotropic filtering level: 1(off), 2, 4, 8, 16</summary>
        public static int AnisotropicFiltering
        {
            get { return Internals.Settings_GetAnisotropicFiltering(); }
            set { Internals.Settings_SetAnisotropicFiltering(value); }
        }

        /// <summary>
        /// How many pixels a simplified model may be off. 0 always draws the
        /// full model, 1 is hard to see, higher is faster.
        /// </summary>
        public static float LodPixelError
        {
            get { return Internals.Settings_GetLodPixelError(); }
            set { Internals.Settings_SetLodPixelError(value); }
        }

        /// <summary>
        /// Texture quality: 0=Full, 1=Half, 2=Quarter, 3=Eighth. Textures load
        /// again in the background when it changes. Images of the UI and
        /// textures without mipmaps always keep their size.
        /// </summary>
        public static int TextureQuality
        {
            get { return Internals.Settings_GetTextureQuality(); }
            set { Internals.Settings_SetTextureQuality(value); }
        }

        /// <summary>
        /// The same for textures in the group Character. A preset sets both.
        /// </summary>
        public static int CharacterTextureQuality
        {
            get { return Internals.Settings_GetCharacterTextureQuality(); }
            set { Internals.Settings_SetCharacterTextureQuality(value); }
        }

        // -- Audio --

        public static float MasterVolume
        {
            get { return Internals.Settings_GetMasterVolume(); }
            set { Internals.Settings_SetMasterVolume(value); }
        }

        public static float MusicVolume
        {
            get { return Internals.Settings_GetMusicVolume(); }
            set { Internals.Settings_SetMusicVolume(value); }
        }

        public static float SFXVolume
        {
            get { return Internals.Settings_GetSFXVolume(); }
            set { Internals.Settings_SetSFXVolume(value); }
        }
    }
}
