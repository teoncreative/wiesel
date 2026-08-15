using System;

namespace WieselEngine
{
    public enum CapsuleAxis
    {
        X = 0,
        Y = 1,
        Z = 2
    }

    public class CapsuleColliderComponent : Component
    {

        public Vector3f Offset
        {
            get
            {
                return new Vector3f(
                    Internals.CapsuleCollider_GetOffsetX(entity.ScenePtr, entity.Id),
                    Internals.CapsuleCollider_GetOffsetY(entity.ScenePtr, entity.Id),
                    Internals.CapsuleCollider_GetOffsetZ(entity.ScenePtr, entity.Id));
            }
            set
            {
                Internals.CapsuleCollider_SetOffsetX(entity.ScenePtr, entity.Id, value.X);
                Internals.CapsuleCollider_SetOffsetY(entity.ScenePtr, entity.Id, value.Y);
                Internals.CapsuleCollider_SetOffsetZ(entity.ScenePtr, entity.Id, value.Z);
            }
        }

        public float Radius
        {
            get { return Internals.CapsuleCollider_GetRadius(entity.ScenePtr, entity.Id); }
            set { Internals.CapsuleCollider_SetRadius(entity.ScenePtr, entity.Id, value); }
        }

        // Height of the cylindrical section only. Total capsule length is
        // Height + 2 * Radius.
        public float Height
        {
            get { return Internals.CapsuleCollider_GetHeight(entity.ScenePtr, entity.Id); }
            set { Internals.CapsuleCollider_SetHeight(entity.ScenePtr, entity.Id, value); }
        }

        public CapsuleAxis Axis
        {
            get { return (CapsuleAxis)Internals.CapsuleCollider_GetAxis(entity.ScenePtr, entity.Id); }
            set { Internals.CapsuleCollider_SetAxis(entity.ScenePtr, entity.Id, (int)value); }
        }

        public bool IsTrigger
        {
            get { return Internals.CapsuleCollider_GetIsTrigger(entity.ScenePtr, entity.Id); }
            set { Internals.CapsuleCollider_SetIsTrigger(entity.ScenePtr, entity.Id, value); }
        }

        public CapsuleColliderComponent(Entity entity) : base(entity) { }
    }
}
