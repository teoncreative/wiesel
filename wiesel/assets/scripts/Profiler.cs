namespace WieselEngine
{
    /// <summary>
    /// Splits the time of a script into named parts for the profiler. Every
    /// script already is a part of its own.
    /// </summary>
    /// <example><code>
    /// Profiler.Begin("Foes");
    /// MoveFoes();
    /// Profiler.End();
    /// </code></example>
    /// <remarks>
    /// Parts can lie in each other, and the same name in the same place adds
    /// up. Use names that stay the same, not one per object. What is still
    /// open when the callback returns ends there. Costs next to nothing while
    /// the profiler is closed.
    /// </remarks>
    public static class Profiler
    {
        public static void Begin(string name)
        {
            Internals.Profiler_Begin(name);
        }

        public static void End()
        {
            Internals.Profiler_End();
        }
    }
}
