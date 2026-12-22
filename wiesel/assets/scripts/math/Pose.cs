namespace WieselEngine
{
    /// <summary>
    /// Where something is and which way it faces.
    /// </summary>
    public struct Pose
    {
        public Vector3f Position;
        /// <summary>
        /// Euler angles in degrees, as <see cref="TransformComponent.Rotation"/>
        /// holds them.
        /// </summary>
        public Vector3f Rotation;
        public Vector3f Forward;
        public Vector3f Up;

        // The engine fills poses as 12 floats in this order.
        internal static Pose FromFloats(float[] values)
        {
            return new Pose
            {
                Position = new Vector3f(values[0], values[1], values[2]),
                Rotation = new Vector3f(values[3], values[4], values[5]),
                Forward = new Vector3f(values[6], values[7], values[8]),
                Up = new Vector3f(values[9], values[10], values[11]),
            };
        }
    }
}
