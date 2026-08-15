using System;

namespace WieselEngine
{
    /// <summary>
    /// Walk-around character driven by a dynamic rigid body.
    ///
    /// <para>Because it is a real body rather than a swept capsule, it stands
    /// on moving platforms, gets shoved by heavy objects and can be knocked
    /// over without any of that being special-cased. The cost is precision:
    /// it can be pushed where a kinematic controller would refuse to go.</para>
    ///
    /// <para>Requires a RigidBodyComponent set to Dynamic and a collider,
    /// normally a capsule. Call Move every frame you want motion; input is
    /// consumed by the physics step and does not persist.</para>
    /// </summary>
    public class CharacterControllerComponent : Component
    {

        public CharacterControllerComponent(Entity entity) : base(entity) { }

        /// <summary>
        /// Horizontal world-space direction to walk in this frame. Magnitude
        /// above 1 is clamped, so a partly-deflected stick walks slower.
        /// Call every frame; it is not remembered between frames.
        /// </summary>
        public void Move(Vector3f direction)
        {
            Internals.CharacterController_Move(entity.ScenePtr, entity.Id,
                direction.X, direction.Y, direction.Z);
        }

        /// <summary>
        /// Requests a jump, which happens on the next physics step if the
        /// character is grounded then. Safe to call on a frame where it is
        /// airborne; the request is cleared either way.
        /// </summary>
        public void Jump()
        {
            Internals.CharacterController_Jump(entity.ScenePtr, entity.Id);
        }

        public bool IsGrounded
        {
            get { return Internals.CharacterController_GetIsGrounded(entity.ScenePtr, entity.Id); }
        }

        /// <summary>
        /// What the character is standing on, or null when airborne. This is
        /// how you tell whether someone is riding the object being hauled.
        /// </summary>
        public Entity GroundEntity
        {
            get
            {
                if (!IsGrounded) return null;
                ulong id = Internals.CharacterController_GetGroundEntity(entity.ScenePtr, entity.Id);
                Entity ground = new Entity(entity.ScenePtr, id);
                return ground.IsValid ? ground : null;
            }
        }

        /// <summary>Surface normal underfoot. World up while airborne.</summary>
        public Vector3f GroundNormal
        {
            get
            {
                return new Vector3f(
                    Internals.CharacterController_GetGroundNormalX(entity.ScenePtr, entity.Id),
                    Internals.CharacterController_GetGroundNormalY(entity.ScenePtr, entity.Id),
                    Internals.CharacterController_GetGroundNormalZ(entity.ScenePtr, entity.Id));
            }
        }

        // -- Feel tuning. All of this belongs in the game's data file. --

        /// <summary>Top horizontal speed in m/s.</summary>
        public float MaxSpeed
        {
            get { return Internals.CharacterController_GetMaxSpeed(entity.ScenePtr, entity.Id); }
            set { Internals.CharacterController_SetMaxSpeed(entity.ScenePtr, entity.Id, value); }
        }

        /// <summary>
        /// How hard the body is pushed toward the speed it wants, in m/s^2.
        /// Higher is snappier; lower feels heavier.
        /// </summary>
        public float Acceleration
        {
            get { return Internals.CharacterController_GetAcceleration(entity.ScenePtr, entity.Id); }
            set { Internals.CharacterController_SetAcceleration(entity.ScenePtr, entity.Id, value); }
        }

        /// <summary>The same while airborne. Low values commit a jump to its arc.</summary>
        public float AirAcceleration
        {
            get { return Internals.CharacterController_GetAirAcceleration(entity.ScenePtr, entity.Id); }
            set { Internals.CharacterController_SetAirAcceleration(entity.ScenePtr, entity.Id, value); }
        }

        public float JumpSpeed
        {
            get { return Internals.CharacterController_GetJumpSpeed(entity.ScenePtr, entity.Id); }
            set { Internals.CharacterController_SetJumpSpeed(entity.ScenePtr, entity.Id, value); }
        }

        /// <summary>
        /// Torque spring keeping the capsule vertical. Zero disables it, which
        /// is what you want if the rigid body locks X and Z rotation instead.
        ///
        /// <para>This is a stabilizer, not a way back up. It resists tipping
        /// and corrects small tilts, but a constant torque cannot always lift
        /// a fallen body's centre of mass, so a character that goes fully over
        /// stays over until the stiffness is raised to suit its mass. Scale it
        /// with mass and gravity rather than by feel alone.</para>
        /// </summary>
        public float UprightStiffness
        {
            get { return Internals.CharacterController_GetUprightStiffness(entity.ScenePtr, entity.Id); }
            set { Internals.CharacterController_SetUprightStiffness(entity.ScenePtr, entity.Id, value); }
        }

        public float UprightDamping
        {
            get { return Internals.CharacterController_GetUprightDamping(entity.ScenePtr, entity.Id); }
            set { Internals.CharacterController_SetUprightDamping(entity.ScenePtr, entity.Id, value); }
        }

        /// <summary>
        /// How far below the origin to look for ground. Too small and the
        /// character flickers between grounded and airborne on bumps; too
        /// large and it thinks it is standing while clearly in the air.
        /// </summary>
        public float GroundCheckDistance
        {
            get { return Internals.CharacterController_GetGroundCheckDistance(entity.ScenePtr, entity.Id); }
            set { Internals.CharacterController_SetGroundCheckDistance(entity.ScenePtr, entity.Id, value); }
        }

        /// <summary>Slopes steeper than this are slid down, not walked up.</summary>
        public float MaxSlopeDegrees
        {
            get { return Internals.CharacterController_GetMaxSlopeDegrees(entity.ScenePtr, entity.Id); }
            set { Internals.CharacterController_SetMaxSlopeDegrees(entity.ScenePtr, entity.Id, value); }
        }

        /// <summary>
        /// Carry the velocity of whatever is underfoot, so standing on a
        /// hauled object moves you with it rather than leaving it to friction.
        /// </summary>
        public bool InheritPlatformVelocity
        {
            get { return Internals.CharacterController_GetInheritPlatformVelocity(entity.ScenePtr, entity.Id); }
            set { Internals.CharacterController_SetInheritPlatformVelocity(entity.ScenePtr, entity.Id, value); }
        }
    }
}
