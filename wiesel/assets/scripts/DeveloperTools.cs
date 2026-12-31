namespace WieselEngine
{
    /// <summary>
    /// What may be opened over the running game: the developer console with
    /// F7 or the key below Escape, and the profiler with F6.
    /// </summary>
    /// <remarks>
    /// An exported game starts with what its project settings allow, and
    /// <c>wiesel-runtime</c> with both. Has no effect in the editor.
    /// </remarks>
    public static class DeveloperTools
    {
        /// <summary>
        /// Whether players may open the console. Taking it away closes it.
        /// </summary>
        public static bool ConsoleAllowed
        {
            get { return Internals.DeveloperTools_GetConsoleAllowed(); }
            set { Internals.DeveloperTools_SetConsoleAllowed(value); }
        }

        /// <summary>
        /// Whether players may open the profiler. Taking it away closes it.
        /// </summary>
        public static bool ProfilerAllowed
        {
            get { return Internals.DeveloperTools_GetProfilerAllowed(); }
            set { Internals.DeveloperTools_SetProfilerAllowed(value); }
        }
    }
}
