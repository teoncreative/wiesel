namespace WieselEngine
{
    /// <summary>
    /// A box of fog, added to the <see cref="Scene.Fog"/> of the scene. It
    /// follows the position, rotation and scale of its entity. Its patches
    /// and their drift are the ones of the scene.
    /// </summary>
    public class FogVolumeComponent : Component
    {
        public FogVolumeComponent(Entity entity) : base(entity) { }

        public bool Enabled
        {
            get { return Internals.FogVolume_GetEnabled(entity.ScenePtr, entity.Id); }
            set { Internals.FogVolume_SetEnabled(entity.ScenePtr, entity.Id, value); }
        }

        /// <summary>From side to side, in meters.</summary>
        public Vector3f Size
        {
            get
            {
                Internals.FogVolume_GetVector(entity.ScenePtr, entity.Id, 0,
                    out float x, out float y, out float z);
                return new Vector3f(x, y, z);
            }
            set { Internals.FogVolume_SetVector(entity.ScenePtr, entity.Id, 0, value.X, value.Y, value.Z); }
        }

        /// <summary>0 to 1, as on the screen.</summary>
        public Vector3f Color
        {
            get
            {
                Internals.FogVolume_GetVector(entity.ScenePtr, entity.Id, 1,
                    out float x, out float y, out float z);
                return new Vector3f(x, y, z);
            }
            set { Internals.FogVolume_SetVector(entity.ScenePtr, entity.Id, 1, value.X, value.Y, value.Z); }
        }

        /// <summary>Per meter.</summary>
        public float Density
        {
            get { return Internals.FogVolume_GetNumber(entity.ScenePtr, entity.Id, 0); }
            set { Internals.FogVolume_SetNumber(entity.ScenePtr, entity.Id, 0, value); }
        }

        /// <summary>Meters from the sides inwards to its full density.</summary>
        public float EdgeSoftness
        {
            get { return Internals.FogVolume_GetNumber(entity.ScenePtr, entity.Id, 1); }
            set { Internals.FogVolume_SetNumber(entity.ScenePtr, entity.Id, 1, value); }
        }
    }
}
