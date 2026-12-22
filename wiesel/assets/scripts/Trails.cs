namespace WieselEngine
{
    /// <summary>
    /// A trail drawn through points a script feeds in, such as the wake of a
    /// projectile that has no entity of its own or whose entity is pooled.
    /// </summary>
    /// <remarks>
    /// The trail belongs to this handle and not to a transform, so reusing
    /// the entity that drew a shot cannot drag the old trail along. Get one
    /// from <see cref="Trails.Begin"/>. A handle whose trail has faded or was
    /// cleared does nothing, so it is safe to keep around.
    /// </remarks>
    public struct Trail
    {
        internal ulong ScenePtr;
        internal ulong Id;

        /// <summary>False once the trail has faded out or was cleared.</summary>
        public bool IsAlive
        {
            get { return Internals.Trails_IsAlive(ScenePtr, Id); }
        }

        /// <summary>
        /// Moves the trail to a world position. Call it at whatever rate the
        /// thing moves, a fixed tick included: points closer together than
        /// the effect's minimum vertex distance are merged, and past its
        /// point limit the oldest are dropped.
        /// </summary>
        public void Append(Vector3f worldPoint)
        {
            Internals.Trails_Append(ScenePtr, Id, worldPoint.X, worldPoint.Y, worldPoint.Z);
        }

        public void Append(float x, float y, float z)
        {
            Internals.Trails_Append(ScenePtr, Id, x, y, z);
        }

        /// <summary>
        /// Ends the trail where it is. What has been drawn fades out in
        /// place over the effect's trail lifetime, then the trail is gone.
        /// To break a trail when its owner teleports, stop it and begin a
        /// new one.
        /// </summary>
        public void Stop()
        {
            Internals.Trails_Stop(ScenePtr, Id);
        }

        /// <summary>Removes the trail at once, without a fade.</summary>
        public void Clear()
        {
            Internals.Trails_Clear(ScenePtr, Id);
        }
    }

    /// <summary>
    /// Starts trails that scripts feed point by point. See <see cref="Trail"/>.
    /// </summary>
    public static class Trails
    {
        /// <summary>
        /// Starts a trail that looks like the trails of a particle effect:
        /// its trail lifetime, minimum vertex distance, point limit, width
        /// and color over the trail, texture and blend mode. The effect's
        /// particles play no part.
        /// </summary>
        /// <param name="width">World units, before the effect's width curve.</param>
        /// <param name="tint">Multiplies the effect's trail color. Null is white.</param>
        /// <param name="scene">Null means the active scene.</param>
        public static Trail Begin(ParticleEffect effect, float width = 1.0f, Vector4f tint = null, Scene scene = null)
        {
            ulong scenePtr = scene != null ? scene.Ptr : 0;
            Trail trail;
            trail.ScenePtr = scenePtr;
            if (effect == null)
            {
                trail.Id = ulong.MaxValue;
                return trail;
            }
            trail.Id = Internals.Trails_Begin(scenePtr, effect.Handle, width,
                tint != null ? tint.X : 1.0f, tint != null ? tint.Y : 1.0f,
                tint != null ? tint.Z : 1.0f, tint != null ? tint.W : 1.0f);
            return trail;
        }

        /// <summary>Trails alive in the scene, fading ones included.</summary>
        public static int Count(Scene scene = null)
        {
            return Internals.Trails_GetCount(scene != null ? scene.Ptr : 0);
        }
    }
}
