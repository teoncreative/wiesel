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
        /// The bytes of the file, or null when it does not exist.
        /// </summary>
        public static byte[] ReadBytes(string virtualPath)
        {
            return Internals.Files_ReadBytes(virtualPath);
        }

        /// <summary>
        /// Writes bytes the way <see cref="WriteText"/> writes text.
        /// </summary>
        public static bool WriteBytes(string virtualPath, byte[] bytes)
        {
            return Internals.Files_WriteBytes(virtualPath, bytes);
        }

        /// <summary>
        /// The files in a folder under <c>user://</c> by name, each with its
        /// whole path, which the other calls take. Files in folders below it
        /// are not among them. Empty when there is no such folder.
        /// </summary>
        public static string[] List(string virtualFolder)
        {
            return Internals.Files_List(virtualFolder);
        }

        /// <summary>
        /// Opens a folder under <c>user://</c> in the file manager of the
        /// system, and makes it before if it is missing. False when that does
        /// not work, and always without a window.
        /// </summary>
        public static bool ShowFolder(string virtualFolder)
        {
            return Internals.Files_ShowFolder(virtualFolder);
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
