namespace WieselEngine
{
    public enum RigidBodyType
    {
        Static = 0,
        Kinematic = 1,
        Dynamic = 2
    }

    public enum MotionQuality
    {
        // Cheapest, and the default. A body moving far enough in one step
        // passes straight through thin geometry.
        Discrete = 0,
        // Sweeps the shape from start to destination each step, so a fast body
        // cannot tunnel. A long thin body spinning fast can still tunnel.
        LinearCast = 1
    }

    public class RigidBodyComponent : Component
    {

        public RigidBodyComponent(Entity entity) : base(entity) { }

        public RigidBodyType Type
        {
            get { return (RigidBodyType)Internals.RigidBody_GetType(entity.ScenePtr, entity.Id); }
            set { Internals.RigidBody_SetType(entity.ScenePtr, entity.Id, (int)value); }
        }

        public float Mass
        {
            get { return Internals.RigidBody_GetMass(entity.ScenePtr, entity.Id); }
            set { Internals.RigidBody_SetMass(entity.ScenePtr, entity.Id, value); }
        }

        public Vector3f LinearVelocity
        {
            get
            {
                return new Vector3f(
                    Internals.RigidBody_GetLinearVelocityX(entity.ScenePtr, entity.Id),
                    Internals.RigidBody_GetLinearVelocityY(entity.ScenePtr, entity.Id),
                    Internals.RigidBody_GetLinearVelocityZ(entity.ScenePtr, entity.Id));
            }
            set
            {
                Internals.RigidBody_SetLinearVelocity(entity.ScenePtr, entity.Id, value.X, value.Y, value.Z);
            }
        }

        public Vector3f AngularVelocity
        {
            get
            {
                return new Vector3f(
                    Internals.RigidBody_GetAngularVelocityX(entity.ScenePtr, entity.Id),
                    Internals.RigidBody_GetAngularVelocityY(entity.ScenePtr, entity.Id),
                    Internals.RigidBody_GetAngularVelocityZ(entity.ScenePtr, entity.Id));
            }
            set
            {
                Internals.RigidBody_SetAngularVelocity(entity.ScenePtr, entity.Id, value.X, value.Y, value.Z);
            }
        }

        public float Friction
        {
            get { return Internals.RigidBody_GetFriction(entity.ScenePtr, entity.Id); }
            set { Internals.RigidBody_SetFriction(entity.ScenePtr, entity.Id, value); }
        }

        public float Restitution
        {
            get { return Internals.RigidBody_GetRestitution(entity.ScenePtr, entity.Id); }
            set { Internals.RigidBody_SetRestitution(entity.ScenePtr, entity.Id, value); }
        }

        public float LinearDamping
        {
            get { return Internals.RigidBody_GetLinearDamping(entity.ScenePtr, entity.Id); }
            set { Internals.RigidBody_SetLinearDamping(entity.ScenePtr, entity.Id, value); }
        }

        public float AngularDamping
        {
            get { return Internals.RigidBody_GetAngularDamping(entity.ScenePtr, entity.Id); }
            set { Internals.RigidBody_SetAngularDamping(entity.ScenePtr, entity.Id, value); }
        }

        // Continuous collision detection. Has no effect on Static bodies.
        // Applies to the live body immediately, so it is safe to switch at
        // runtime, for example only while an object is falling fast.
        public MotionQuality MotionQuality
        {
            get { return (MotionQuality)Internals.RigidBody_GetMotionQuality(entity.ScenePtr, entity.Id); }
            set { Internals.RigidBody_SetMotionQuality(entity.ScenePtr, entity.Id, (int)value); }
        }

        public void AddForce(Vector3f force)
        {
            Internals.RigidBody_AddForce(entity.ScenePtr, entity.Id, force.X, force.Y, force.Z);
        }

        public void AddImpulse(Vector3f impulse)
        {
            Internals.RigidBody_AddImpulse(entity.ScenePtr, entity.Id, impulse.X, impulse.Y, impulse.Z);
        }

        // Apply a force at a world-space point. Off-center points also produce
        // torque, which is what makes a body tip or spin when pushed at an edge.
        public void AddForceAtPosition(Vector3f force, Vector3f position)
        {
            Internals.RigidBody_AddForceAtPosition(entity.ScenePtr, entity.Id,
                force.X, force.Y, force.Z, position.X, position.Y, position.Z);
        }

        // Apply an instantaneous impulse at a world-space point.
        public void AddImpulseAtPosition(Vector3f impulse, Vector3f position)
        {
            Internals.RigidBody_AddImpulseAtPosition(entity.ScenePtr, entity.Id,
                impulse.X, impulse.Y, impulse.Z, position.X, position.Y, position.Z);
        }

        public void AddTorque(Vector3f torque)
        {
            Internals.RigidBody_AddTorque(entity.ScenePtr, entity.Id, torque.X, torque.Y, torque.Z);
        }
    }
}
