using System;

namespace WieselEngine
{
    /// <summary>Keeps the name of a type or member in an exported game.</summary>
    /// <remarks>
    /// The scripts of an exported game lose their names. What the engine looks
    /// up by name keeps it by itself: behaviors, their public fields and
    /// callbacks, RPCs. This is for what the game looks up itself, through
    /// reflection or by turning an enum into text. On a type it holds for its
    /// members as well.
    /// </remarks>
    [AttributeUsage(AttributeTargets.All)]
    public class KeepNameAttribute : Attribute
    {
    }
}
