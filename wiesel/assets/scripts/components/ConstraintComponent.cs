using System;

namespace WieselEngine
{
    public enum ConstraintType
    {
        // Welds the two bodies together. No degrees of freedom.
        Fixed = 0,
        // Holds two anchor points together, leaving rotation free. A ball joint.
        Point = 1,
        // Holds two anchor points a set distance apart. Chain these to build a
        // rope. Give it a spring frequency to make it stretchy.
        Distance = 2,
        // Rotation about one axis, optionally angle limited.
        Hinge = 3,
        // Translation along one axis, optionally range limited.
        Slider = 4
    }

    /// <summary>
    /// A physics constraint between this entity's body and another.
    /// One per entity; for several constraints on one object, put each on a
    /// child entity.
    ///
    /// <para>Most properties bake into the constraint when it is built, so
    /// setting them rebuilds it on the next frame. Enabled and BreakForce are
    /// the exceptions and apply immediately.</para>
    /// </summary>
    public class ConstraintComponent : Component
    {

        public ConstraintComponent(Entity entity) : base(entity) { }

        public ConstraintType Type
        {
            get { return (ConstraintType)Internals.Constraint_GetType(entity.ScenePtr, entity.Id); }
            set { Internals.Constraint_SetType(entity.ScenePtr, entity.Id, (int)value); }
        }

        /// <summary>
        /// The other body. Null constrains to the world instead, which is how
        /// one end of a rope gets pinned to a fixed point.
        /// </summary>
        public Entity Target
        {
            get
            {
                ulong id = Internals.Constraint_GetTarget(entity.ScenePtr, entity.Id);
                if (id == 0) return null;
                Entity target = new Entity(entity.ScenePtr, id);
                return target.IsValid ? target : null;
            }
            set
            {
                Internals.Constraint_SetTarget(entity.ScenePtr, entity.Id,
                    value != null ? value.Id : 0);
            }
        }

        /// <summary>Anchor on this entity, in its local space.</summary>
        public Vector3f AnchorA
        {
            get
            {
                return new Vector3f(
                    Internals.Constraint_GetAnchorAX(entity.ScenePtr, entity.Id),
                    Internals.Constraint_GetAnchorAY(entity.ScenePtr, entity.Id),
                    Internals.Constraint_GetAnchorAZ(entity.ScenePtr, entity.Id));
            }
            set { Internals.Constraint_SetAnchorA(entity.ScenePtr, entity.Id, value.X, value.Y, value.Z); }
        }

        /// <summary>
        /// Anchor on the target, in the target's local space. With no target
        /// this is a world position.
        /// </summary>
        public Vector3f AnchorB
        {
            get
            {
                return new Vector3f(
                    Internals.Constraint_GetAnchorBX(entity.ScenePtr, entity.Id),
                    Internals.Constraint_GetAnchorBY(entity.ScenePtr, entity.Id),
                    Internals.Constraint_GetAnchorBZ(entity.ScenePtr, entity.Id));
            }
            set { Internals.Constraint_SetAnchorB(entity.ScenePtr, entity.Id, value.X, value.Y, value.Z); }
        }

        /// <summary>Hinge or slider axis, in this entity's local space.</summary>
        public Vector3f Axis
        {
            get
            {
                return new Vector3f(
                    Internals.Constraint_GetAxisX(entity.ScenePtr, entity.Id),
                    Internals.Constraint_GetAxisY(entity.ScenePtr, entity.Id),
                    Internals.Constraint_GetAxisZ(entity.ScenePtr, entity.Id));
            }
            set { Internals.Constraint_SetAxis(entity.ScenePtr, entity.Id, value.X, value.Y, value.Z); }
        }

        /// <summary>
        /// Distance only. Negative means "whatever distance the anchors start
        /// at", which is the usual choice for a rope segment.
        /// </summary>
        public float MinDistance
        {
            get { return Internals.Constraint_GetMinDistance(entity.ScenePtr, entity.Id); }
            set { Internals.Constraint_SetMinDistance(entity.ScenePtr, entity.Id, value); }
        }

        public float MaxDistance
        {
            get { return Internals.Constraint_GetMaxDistance(entity.ScenePtr, entity.Id); }
            set { Internals.Constraint_SetMaxDistance(entity.ScenePtr, entity.Id, value); }
        }

        /// <summary>Hinge: degrees, within [-180, 0]. Slider: meters.</summary>
        public float LimitMin
        {
            get { return Internals.Constraint_GetLimitMin(entity.ScenePtr, entity.Id); }
            set { Internals.Constraint_SetLimitMin(entity.ScenePtr, entity.Id, value); }
        }

        /// <summary>Hinge: degrees, within [0, 180]. Slider: meters.</summary>
        public float LimitMax
        {
            get { return Internals.Constraint_GetLimitMax(entity.ScenePtr, entity.Id); }
            set { Internals.Constraint_SetLimitMax(entity.ScenePtr, entity.Id, value); }
        }

        /// <summary>
        /// Oscillation rate in Hz. Zero leaves the limit hard; above zero the
        /// constraint behaves as a spring. This and Damping are the rope's
        /// stiffness controls.
        /// </summary>
        public float SpringFrequency
        {
            get { return Internals.Constraint_GetSpringFrequency(entity.ScenePtr, entity.Id); }
            set { Internals.Constraint_SetSpringFrequency(entity.ScenePtr, entity.Id, value); }
        }

        /// <summary>Damping ratio: 0 is undamped, 1 is critically damped.</summary>
        public float SpringDamping
        {
            get { return Internals.Constraint_GetSpringDamping(entity.ScenePtr, entity.Id); }
            set { Internals.Constraint_SetSpringDamping(entity.ScenePtr, entity.Id, value); }
        }

        /// <summary>
        /// Force in newtons at which the constraint gives way. Zero never
        /// breaks. Applies immediately, without a rebuild.
        /// </summary>
        public float BreakForce
        {
            get { return Internals.Constraint_GetBreakForce(entity.ScenePtr, entity.Id); }
            set { Internals.Constraint_SetBreakForce(entity.ScenePtr, entity.Id, value); }
        }

        /// <summary>Applies immediately, without a rebuild.</summary>
        public bool Enabled
        {
            get { return Internals.Constraint_GetEnabled(entity.ScenePtr, entity.Id); }
            set { Internals.Constraint_SetEnabled(entity.ScenePtr, entity.Id, value); }
        }

        /// <summary>True once BreakForce was exceeded. Latches until Reset.</summary>
        public bool IsBroken
        {
            get { return Internals.Constraint_GetIsBroken(entity.ScenePtr, entity.Id); }
        }

        /// <summary>Clears the broken state and rebuilds on the next frame.</summary>
        public void Reset()
        {
            Internals.Constraint_Reset(entity.ScenePtr, entity.Id);
        }
    }
}
