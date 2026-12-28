namespace WieselEngine
{
    /// <summary>
    /// A .txt, .json or .csv asset, for data a game brings along. What a game
    /// writes itself goes through <see cref="Files"/>.
    /// </summary>
    public class TextAsset : Asset
    {
        /// <summary>
        /// Reads the content, each time it is asked for. Null when the asset
        /// does not exist.
        /// </summary>
        public string ReadText()
        {
            return Internals.TextAsset_ReadText(Handle);
        }

        /// <summary>
        /// Last modification in seconds since the epoch, for reloading while
        /// the game runs. Always 0 in an exported game.
        /// </summary>
        public long ModifiedTime
        {
            get { return Internals.TextAsset_GetModifiedTime(Handle); }
        }
    }
}
