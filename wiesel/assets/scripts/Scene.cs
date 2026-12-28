namespace WieselEngine
{
    public class Scene
    {
        private ulong scenePtr;

        internal ulong Ptr { get { return scenePtr; } }

        internal Scene(ulong scenePtr)
        {
            this.scenePtr = scenePtr;
        }

        public string Name
        {
            get { return Internals.Scene_GetName(scenePtr); }
        }

        /// <summary>
        /// The sky and the light that comes from it. Null is the engine's own.
        /// Setting it loads the picture right away.
        /// </summary>
        public Skybox Skybox
        {
            get
            {
                string handle = Internals.Scene_GetSkybox(scenePtr);
                return handle == "" ? null : new Skybox { Handle = handle };
            }
            set
            {
                Internals.Scene_SetSkybox(scenePtr, value != null ? value.Handle : "");
            }
        }

        /// <summary>
        /// The fog in its air. Without a density there is none. For fog in one
        /// place see <see cref="FogVolumeComponent"/>.
        /// </summary>
        public SceneFog Fog
        {
            get { return new SceneFog(scenePtr); }
        }

        public Entity CreateEntity(string name)
        {
            return Internals.Scene_CreateEntity(scenePtr, name);
        }

        public Entity FindEntity(string name)
        {
            return Internals.Scene_FindEntity(scenePtr, name);
        }

        public Entity[] FindEntitiesByTag(string tag)
        {
            Entity[] result = Internals.Scene_FindEntitiesByTag(scenePtr, tag);
            if (result == null)
            {
                return new Entity[0];
            }
            return result;
        }

        public void DestroyEntity(Entity entity)
        {
            Internals.Scene_DestroyEntity(scenePtr, entity.Id);
        }

        public bool IsValid
        {
            get { return scenePtr != 0; }
        }

        public override bool Equals(object obj)
        {
            if (obj is Scene other)
            {
                return scenePtr == other.scenePtr;
            }
            return false;
        }

        public override int GetHashCode()
        {
            return scenePtr.GetHashCode();
        }

        public static bool operator ==(Scene a, Scene b)
        {
            if (ReferenceEquals(a, b))
            {
                return true;
            }
            if (ReferenceEquals(a, null) || ReferenceEquals(b, null))
            {
                return false;
            }
            return a.scenePtr == b.scenePtr;
        }

        public static bool operator !=(Scene a, Scene b)
        {
            return !(a == b);
        }
    }
}
