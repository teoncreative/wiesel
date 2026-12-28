namespace WieselEngine
{
    /// <summary>
    /// Fog over a whole scene: everything below a height, lit by its lights.
    /// It has no lower end, so it is thickest where the ground is lowest.
    /// Get it from <see cref="Scene.Fog"/>. Changes show in the next frame.
    /// </summary>
    public class SceneFog
    {
        private readonly ulong scenePtr;

        internal SceneFog(ulong scenePtr)
        {
            this.scenePtr = scenePtr;
        }

        /// <summary>Per meter. 0 is no fog.</summary>
        public float Density
        {
            get { return Internals.Scene_GetFogNumber(scenePtr, 0); }
            set { Internals.Scene_SetFogNumber(scenePtr, 0, value); }
        }

        /// <summary>Where it ends at the top, in the world.</summary>
        public float Height
        {
            get { return Internals.Scene_GetFogNumber(scenePtr, 1); }
            set { Internals.Scene_SetFogNumber(scenePtr, 1, value); }
        }

        /// <summary>Meters from the top down to its full density.</summary>
        public float Softness
        {
            get { return Internals.Scene_GetFogNumber(scenePtr, 2); }
            set { Internals.Scene_SetFogNumber(scenePtr, 2, value); }
        }

        /// <summary>Meters of one of the patches it drifts by in.</summary>
        public float NoiseSize
        {
            get { return Internals.Scene_GetFogNumber(scenePtr, 3); }
            set { Internals.Scene_SetFogNumber(scenePtr, 3, value); }
        }

        /// <summary>0 is even fog, 1 has holes in it.</summary>
        public float NoiseStrength
        {
            get { return Internals.Scene_GetFogNumber(scenePtr, 4); }
            set { Internals.Scene_SetFogNumber(scenePtr, 4, value); }
        }

        /// <summary>The most it covers of what is behind it, volumes included, 0 to 1.</summary>
        public float MaxOpacity
        {
            get { return Internals.Scene_GetFogNumber(scenePtr, 5); }
            set { Internals.Scene_SetFogNumber(scenePtr, 5, value); }
        }

        /// <summary>0 to 1, as on the screen.</summary>
        public Vector3f Color
        {
            get
            {
                Internals.Scene_GetFogVector(scenePtr, 0, out float x, out float y, out float z);
                return new Vector3f(x, y, z);
            }
            set { Internals.Scene_SetFogVector(scenePtr, 0, value.X, value.Y, value.Z); }
        }

        /// <summary>Meters per second the patches move.</summary>
        public Vector3f Drift
        {
            get
            {
                Internals.Scene_GetFogVector(scenePtr, 1, out float x, out float y, out float z);
                return new Vector3f(x, y, z);
            }
            set { Internals.Scene_SetFogVector(scenePtr, 1, value.X, value.Y, value.Z); }
        }
    }
}
