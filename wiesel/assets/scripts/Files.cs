namespace WieselEngine
{
    /// <summary>
    /// Reads and writes the files of the player.
    /// </summary>
    /// <remarks>
    /// Every path starts with <c>user://</c>, the game's own directory for
    /// saves and settings. It sits in the user's data folder under the game's
    /// name, so a game run from the editor and the built game see the same
    /// files. What ships with the game is an asset, see
    /// <see cref="TextAsset"/>.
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
        /// is no such file.
        /// </summary>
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
