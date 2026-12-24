namespace WieselEngine
{
    /// <summary>
    /// Keeps an entity on a bone, or on any other named node, of the rig
    /// above it: a weapon in a hand, a hat on a head. For an offset put what
    /// is drawn on a child of this entity.
    /// </summary>
    public class BoneAttachmentComponent : Component
    {
        public BoneAttachmentComponent(Entity entity) : base(entity) { }

        public string Bone
        {
            get { return Internals.BoneAttachment_GetBone(entity.ScenePtr, entity.Id); }
            set { Internals.BoneAttachment_SetBone(entity.ScenePtr, entity.Id, value); }
        }
    }
}
