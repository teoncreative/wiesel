namespace WieselEngine
{
    /// <summary>
    /// A camera-facing ribbon through a list of points: beams, lightning
    /// between two moving targets, paths. Move the points from a script and
    /// the ribbon follows. Points are relative to the entity unless
    /// <see cref="WorldSpace"/> is set.
    /// </summary>
    public class LineRendererComponent : Component
    {
        public LineRendererComponent(Entity entity) : base(entity) { }

        public bool Enabled
        {
            get { return Internals.LineRenderer_GetFlag(entity.ScenePtr, entity.Id, 0); }
            set { Internals.LineRenderer_SetFlag(entity.ScenePtr, entity.Id, 0, value); }
        }

        public bool WorldSpace
        {
            get { return Internals.LineRenderer_GetFlag(entity.ScenePtr, entity.Id, 1); }
            set { Internals.LineRenderer_SetFlag(entity.ScenePtr, entity.Id, 1, value); }
        }

        /// <summary>Joins the last point back to the first.</summary>
        public bool Loop
        {
            get { return Internals.LineRenderer_GetFlag(entity.ScenePtr, entity.Id, 2); }
            set { Internals.LineRenderer_SetFlag(entity.ScenePtr, entity.Id, 2, value); }
        }

        public float Width
        {
            get { return Internals.LineRenderer_GetWidth(entity.ScenePtr, entity.Id); }
            set { Internals.LineRenderer_SetWidth(entity.ScenePtr, entity.Id, value); }
        }

        /// <summary>
        /// Share of the line's color, 0 to 1, that goes to bloom when the
        /// game's bloom is selective. With plain bloom the line glows by its
        /// brightness and this is not read.
        /// </summary>
        public float Glow
        {
            get { return Internals.LineRenderer_GetGlow(entity.ScenePtr, entity.Id); }
            set { Internals.LineRenderer_SetGlow(entity.ScenePtr, entity.Id, value); }
        }

        public void SetTint(float r, float g, float b, float a = 1.0f)
        {
            Internals.LineRenderer_SetTint(entity.ScenePtr, entity.Id, r, g, b, a);
        }

        public int PointCount
        {
            get { return Internals.LineRenderer_GetPointCount(entity.ScenePtr, entity.Id); }
        }

        public Vector3f GetPoint(int index)
        {
            Internals.LineRenderer_GetPoint(entity.ScenePtr, entity.Id, index,
                out float x, out float y, out float z);
            return new Vector3f(x, y, z);
        }

        /// <summary>Moves one point. An index past the end is ignored.</summary>
        public void SetPoint(int index, float x, float y, float z)
        {
            Internals.LineRenderer_SetPoint(entity.ScenePtr, entity.Id, index, x, y, z);
        }

        public void SetPoint(int index, Vector3f point)
        {
            SetPoint(index, point.X, point.Y, point.Z);
        }

        /// <summary>
        /// Replaces every point in one call. For a line that changes each
        /// frame, keep one array around and refill it.
        /// </summary>
        public void SetPoints(Vector3f[] points)
        {
            int count = points != null ? points.Length : 0;
            if (buffer == null || buffer.Length != count * 3)
            {
                buffer = new float[count * 3];
            }
            for (int i = 0; i < count; i++)
            {
                buffer[i * 3] = points[i].X;
                buffer[i * 3 + 1] = points[i].Y;
                buffer[i * 3 + 2] = points[i].Z;
            }
            Internals.LineRenderer_SetPoints(entity.ScenePtr, entity.Id, buffer);
        }

        /// <summary>A straight line between two points.</summary>
        public void SetEnds(Vector3f start, Vector3f end)
        {
            if (buffer == null || buffer.Length != 6)
            {
                buffer = new float[6];
            }
            buffer[0] = start.X;
            buffer[1] = start.Y;
            buffer[2] = start.Z;
            buffer[3] = end.X;
            buffer[4] = end.Y;
            buffer[5] = end.Z;
            Internals.LineRenderer_SetPoints(entity.ScenePtr, entity.Id, buffer);
        }

        // x, y, z per point, reused between calls.
        private float[] buffer;
    }
}
