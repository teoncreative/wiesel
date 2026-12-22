namespace WieselEngine
{
    /// <summary>
    /// What <see cref="MeshRendererComponent"/> and
    /// <see cref="SkinnedMeshRendererComponent"/> share. Changes made here
    /// apply to this entity only: the material asset stays as it is for every
    /// other entity that uses it, and the entities still batch together.
    /// </summary>
    public abstract class MeshRendererBase : Component
    {
        protected MeshRendererBase(Entity entity) : base(entity) { }

        public bool Enabled
        {
            get { return Internals.MeshRenderer_GetEnabled(entity.ScenePtr, entity.Id); }
            set { Internals.MeshRenderer_SetEnabled(entity.ScenePtr, entity.Id, value); }
        }

        /// <summary>Whether the mesh takes part in shadows.</summary>
        public bool Shadows
        {
            get { return Internals.MeshRenderer_GetShadows(entity.ScenePtr, entity.Id); }
            set { Internals.MeshRenderer_SetShadows(entity.ScenePtr, entity.Id, value); }
        }

        private const int TintProperty = 0;
        private const int ShaderParamsProperty = 1;

        private Vector4f GetOverride(int property)
        {
            Internals.MeshRenderer_GetOverride(entity.ScenePtr, entity.Id, property,
                out float x, out float y, out float z, out float w);
            return new Vector4f(x, y, z, w);
        }

        /// <summary>
        /// Color multiplied into the surface. Reads the material's tint until
        /// it is set here; <see cref="ClearTint"/> goes back to that.
        /// </summary>
        public Vector4f Tint
        {
            get { return GetOverride(TintProperty); }
            set { SetTint(value.X, value.Y, value.Z, value.W); }
        }

        public void SetTint(float r, float g, float b, float a = 1.0f)
        {
            Internals.MeshRenderer_SetOverride(entity.ScenePtr, entity.Id, TintProperty, r, g, b, a);
        }

        public void ClearTint()
        {
            Internals.MeshRenderer_ClearOverride(entity.ScenePtr, entity.Id, TintProperty);
        }

        /// <summary>
        /// What the material's surface shader reads as SurfaceInput.params
        /// for this entity, such as a hit flash amount or a ring's phase.
        /// Reads the material's Shader Params until it is set here.
        /// </summary>
        public Vector4f ShaderParams
        {
            get { return GetOverride(ShaderParamsProperty); }
            set { SetShaderParams(value.X, value.Y, value.Z, value.W); }
        }

        public void SetShaderParams(float x, float y = 0.0f, float z = 0.0f, float w = 0.0f)
        {
            Internals.MeshRenderer_SetOverride(entity.ScenePtr, entity.Id, ShaderParamsProperty, x, y, z, w);
        }

        public void ClearShaderParams()
        {
            Internals.MeshRenderer_ClearOverride(entity.ScenePtr, entity.Id, ShaderParamsProperty);
        }

        /// <summary>
        /// Draws with another material. Null goes back to the material the
        /// mesh was imported with. Overrides such as the tint are kept.
        /// </summary>
        public void SetMaterial(Material material)
        {
            Internals.MeshRenderer_SetMaterial(entity.ScenePtr, entity.Id,
                material != null ? material.Handle : "");
        }

        /// <summary>
        /// World pose of a named node of the model this renderer draws: a
        /// socket to attach to or aim along, or a bone.
        /// </summary>
        /// <remarks>
        /// On a skinned mesh the node follows the animation. Transforms and
        /// animation update after <see cref="MonoBehavior.OnUpdate"/>, so
        /// there the pose is last frame's; in
        /// <see cref="MonoBehavior.OnLateUpdate"/> it is this frame's. False
        /// while the model is still loading or when it has no node of that
        /// name.
        /// </remarks>
        public bool TryGetNodePose(string nodeName, out Pose pose)
        {
            float[] values = new float[12];
            bool found = Internals.Entity_GetModelNodePose(entity.ScenePtr, entity.Id, nodeName, values);
            pose = Pose.FromFloats(values);
            return found;
        }
    }

    /// <summary>Draws one static mesh of a model.</summary>
    public class MeshRendererComponent : MeshRendererBase
    {
        public MeshRendererComponent(Entity entity) : base(entity) { }

        public int MeshIndex
        {
            get { return Internals.MeshRenderer_GetMeshIndex(entity.ScenePtr, entity.Id); }
        }

        /// <summary>
        /// Swaps the mesh. The material follows the new mesh unless
        /// <paramref name="keepMaterial"/> is set.
        /// </summary>
        public void SetMesh(Model model, int meshIndex = 0, bool keepMaterial = false)
        {
            if (model == null || !model.IsValid())
            {
                return;
            }
            Internals.MeshRenderer_SetMesh(entity.ScenePtr, entity.Id, model.Handle,
                meshIndex, keepMaterial);
        }
    }

    /// <summary>Draws one bone-animated mesh of a model.</summary>
    public class SkinnedMeshRendererComponent : MeshRendererBase
    {
        public SkinnedMeshRendererComponent(Entity entity) : base(entity) { }
    }
}
