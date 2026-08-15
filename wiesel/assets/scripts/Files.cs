namespace WieselEngine
{
    /// <summary>
    /// Reads files through the engine's virtual file system.
    /// </summary>
    /// <remarks>
    /// Paths are VFS paths (<c>app://</c>, <c>engine://</c>), not filesystem
    /// paths. Going through the VFS rather than System.IO is what lets a game
    /// read the same file from a loose assets directory during development and
    /// from a packed archive after bundling, where no filesystem path exists.
    /// </remarks>
    public static class Files
    {
        /// <summary>
        /// Contents of the file, or null when it does not exist.
        /// </summary>
        public static string ReadText(string virtualPath)
        {
            return Internals.Files_ReadText(virtualPath);
        }

        public static bool Exists(string virtualPath)
        {
            return Internals.Files_Exists(virtualPath);
        }

        /// <summary>
        /// Last modification time in seconds since the epoch, or 0 when there
        /// is no file on disk behind the path.
        /// </summary>
        /// <remarks>
        /// A packed archive has no filesystem path, so this returns 0 there.
        /// Hot reload built on this switches itself off in a shipped build
        /// without needing a separate flag.
        /// </remarks>
        public static long GetModifiedTime(string virtualPath)
        {
            return Internals.Files_GetModifiedTime(virtualPath);
        }
    }
}
