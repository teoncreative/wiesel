namespace WieselEngine
{
    /// <summary>
    /// Pixels at each side of the screen.
    /// </summary>
    public struct Insets
    {
        public float Left, Top, Right, Bottom;
    }

    public static class Screen
    {
        /// <summary>
        /// What a notch, round corners or a bar of the system cover at each side,
        /// in the pixels of <see cref="Input.MousePosition"/>. All 0 on a desktop.
        /// Changes when the player turns the phone around.
        /// </summary>
        public static Insets SafeInsets
        {
            get
            {
                Insets insets;
                Internals.Screen_GetSafeInsets(out insets.Left, out insets.Top, out insets.Right, out insets.Bottom);
                return insets;
            }
        }
    }
}
