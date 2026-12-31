using System;

namespace WieselEngine
{
    /// <summary>
    /// What the Discord profile of the player shows about the game.
    /// </summary>
    /// <remarks>
    /// Images are keys of pictures from the developer portal or https
    /// addresses. Texts need two characters and are cut after 128 bytes, a
    /// letter such as <c>ş</c> takes two.
    /// </remarks>
    public sealed class DiscordStatus
    {
        /// <summary>The first line.</summary>
        public string Details;
        /// <summary>The second line.</summary>
        public string State;
        public string LargeImage;
        /// <summary>Shown over the image.</summary>
        public string LargeText;
        public string SmallImage;
        public string SmallText;
        /// <summary>When the clock started, null for none.</summary>
        public DateTime? Since;
        /// <summary>Shown as "2 of 4" with <see cref="Most"/>.</summary>
        public int Players;
        /// <summary>0 leaves the players out.</summary>
        public int Most;
    }

    /// <summary>
    /// The status of the game in the Discord of the player. The project
    /// settings have to name the game's Discord application. Does nothing in
    /// the editor, which shows its own status, and without Discord.
    /// </summary>
    public static class Discord
    {
        /// <summary>
        /// Shows a status until the next one. Discord takes one every few
        /// seconds, of several in a short time the last one counts.
        /// </summary>
        public static void Show(DiscordStatus status)
        {
            if (status == null)
            {
                Clear();
                return;
            }
            long since = 0;
            if (status.Since.HasValue)
            {
                DateTime epoch = new DateTime(1970, 1, 1, 0, 0, 0, DateTimeKind.Utc);
                since = (long)(status.Since.Value.ToUniversalTime() - epoch).TotalSeconds;
            }
            Internals.Discord_Show(status.Details, status.State, status.LargeImage, status.LargeText,
                status.SmallImage, status.SmallText, since, status.Players, status.Most);
        }

        public static void Clear()
        {
            Internals.Discord_Clear();
        }
    }
}
