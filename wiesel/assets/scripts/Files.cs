namespace WieselEngine
{
    /// <summary>
    /// Reads and writes files through the engine's virtual file system.
    /// </summary>
    /// <remarks>
    /// Paths are VFS paths (<c>app://</c>, <c>engine://</c>, <c>user://</c>),
    /// not filesystem paths. Going through the VFS rather than System.IO is
    /// what lets a game read the same file from a loose assets directory
    /// during development and from a packed archive after bundling, where no
    /// filesystem path exists.
    ///
    /// <c>user://</c> is the game's own writable directory, for saves and
    /// settings. It sits in the user's data folder under the game's name, so
    /// a game run from the editor and the built game see the same files. It
    /// is the only place a game can write.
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

        /// <summary>
        /// Writes a text file under <c>user://</c>, creating folders as
        /// needed. False when the path is elsewhere or the write failed.
        /// </summary>
        /// <remarks>
        /// An existing file is replaced only once the new content is fully on
        /// disk, so a crash mid-save leaves the old save readable.
        /// </remarks>
        public static bool WriteText(string virtualPath, string text)
        {
            return Internals.Files_WriteText(virtualPath, text);
        }

        /// <summary>
        /// Deletes a file under <c>user://</c>. False when there was none.
        /// </summary>
        public static bool Delete(string virtualPath)
        {
            return Internals.Files_Delete(virtualPath);
        }
    }
}
