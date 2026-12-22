namespace WieselEngine
{
    /// <summary>
    /// A model asset (.fbx, .gltf, ...). Hand it to
    /// <see cref="MeshRendererComponent.SetMesh"/> with the index of the mesh
    /// inside it.
    /// </summary>
    public class Model : Asset
    {
        /// <summary>
        /// Where a named node of the model sits: a socket such as a muzzle or
        /// a hand, placed in the modeling tool as an empty.
        /// </summary>
        /// <remarks>
        /// The pose is relative to the mesh with the given index, which is
        /// how the node sits on an entity drawing that mesh:
        /// <c>entity.Transform.LocalToWorldPoint(pose.Position)</c> is then
        /// its world position. A negative index gives the node in the
        /// model's own space. This is the model as authored and ignores
        /// animation; for the animated pose ask the renderer
        /// (<see cref="MeshRendererBase.TryGetNodePose"/>).
        /// False while the model is still loading or when it has no node of
        /// that name.
        /// </remarks>
        public bool TryGetNodePose(string nodeName, out Pose pose, int relativeToMesh = -1)
        {
            float[] values = new float[12];
            bool found = Internals.Model_GetNodePose(Handle, nodeName, relativeToMesh, values);
            pose = Pose.FromFloats(values);
            return found;
        }
    }
}
