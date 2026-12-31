namespace WieselEngine
{
    /// <summary>
    /// Which code is running, to come back to it later.
    /// </summary>
    /// <remarks>
    /// Commits are short ones of git, such as <c>86463ae</c>. A <c>+</c>
    /// behind one means that there were changes which are not in it.
    /// </remarks>
    public static class Application
    {
        /// <summary>
        /// The commit of the game's project when its scripts were compiled,
        /// or when it was exported. Empty without git.
        /// </summary>
        public static string GameCommit
        {
            get { return Internals.Application_GetGameCommit(); }
        }

        /// <summary>
        /// Twelve hex digits for the files that the project settings name
        /// under compatibility. Two versions of the game fit together when
        /// they have the same ones. Empty when the settings name none.
        /// </summary>
        public static string Compatibility
        {
            get { return Internals.Application_GetCompatibility(); }
        }

        /// <summary>
        /// The commit the engine was built from. Empty without git.
        /// </summary>
        public static string EngineCommit
        {
            get { return Internals.Application_GetEngineCommit(); }
        }
    }
}
