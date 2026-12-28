namespace WieselEngine
{
    public struct RaycastHit
    {
        public Entity Entity;
        public Vector3f Point;
        public Vector3f Normal;
        public float Distance;
    }

    public static class Physics
    {
        public static bool Raycast(Entity source, Vector3f origin, Vector3f direction, float maxDistance, out RaycastHit hit, Entity ignoreEntity = null)
        {
            ulong scenePtr = source.ScenePtr;
            ulong ignoreId = ignoreEntity != null ? ignoreEntity.Id : Entity.NoId;
            return RaycastInternal(scenePtr, origin, direction, maxDistance, out hit, ignoreId);
        }

        public static bool Raycast(Scene scene, Vector3f origin, Vector3f direction, float maxDistance, out RaycastHit hit)
        {
            return RaycastInternal(scene.Ptr, origin, direction, maxDistance, out hit, Entity.NoId);
        }

        public static Entity[] OverlapBox(Entity source, Vector3f center, Vector3f halfExtents)
        {
            return OverlapBoxInternal(source.ScenePtr, center, halfExtents);
        }

        public static Entity[] OverlapBox(Scene scene, Vector3f center, Vector3f halfExtents)
        {
            return OverlapBoxInternal(scene.Ptr, center, halfExtents);
        }

        public static Entity[] OverlapSphere(Entity source, Vector3f center, float radius)
        {
            return OverlapSphereInternal(source.ScenePtr, center, radius);
        }

        public static Entity[] OverlapSphere(Scene scene, Vector3f center, float radius)
        {
            return OverlapSphereInternal(scene.Ptr, center, radius);
        }

        // Physics runs on a fixed step, independent of frame rate, and
        // rendering interpolates between the last two steps. Constraint chains
        // (ropes, joints) need a high rate to stay stable: 1/90 or 1/120 costs
        // CPU but behaves far better than the 1/60 default.
        public static float GetFixedTimeStep(Entity source)
        {
            return Internals.Physics_GetFixedTimeStep(source.ScenePtr);
        }

        public static float GetFixedTimeStep(Scene scene)
        {
            return Internals.Physics_GetFixedTimeStep(scene.Ptr);
        }

        public static void SetFixedTimeStep(Entity source, float step)
        {
            Internals.Physics_SetFixedTimeStep(source.ScenePtr, step);
        }

        public static void SetFixedTimeStep(Scene scene, float step)
        {
            Internals.Physics_SetFixedTimeStep(scene.Ptr, step);
        }

        // Upper bound on fixed steps run in a single frame. On hitting it the
        // leftover time is dropped, so a stall makes physics run slow rather
        // than making the next frame even longer.
        public static int GetMaxStepsPerFrame(Entity source)
        {
            return Internals.Physics_GetMaxStepsPerFrame(source.ScenePtr);
        }

        public static int GetMaxStepsPerFrame(Scene scene)
        {
            return Internals.Physics_GetMaxStepsPerFrame(scene.Ptr);
        }

        public static void SetMaxStepsPerFrame(Entity source, int steps)
        {
            Internals.Physics_SetMaxStepsPerFrame(source.ScenePtr, steps);
        }

        public static void SetMaxStepsPerFrame(Scene scene, int steps)
        {
            Internals.Physics_SetMaxStepsPerFrame(scene.Ptr, steps);
        }

        /// <summary>Solver iterations per fixed step. Jolt's defaults are 10 and 2.</summary>
        /// <remarks>
        /// Long constraint chains need more than the default. Solver error
        /// travels one link per iteration, so a twenty segment rope solved with
        /// two position steps hangs about twice its own length no matter how
        /// stiff each individual link is. Raising position steps is what fixes
        /// that; the gain flattens out somewhere past sixteen.
        /// </remarks>
        public static void SetSolverIterations(Entity source, int velocitySteps, int positionSteps)
        {
            Internals.Physics_SetSolverIterations(source.ScenePtr, velocitySteps, positionSteps);
        }

        public static void SetSolverIterations(Scene scene, int velocitySteps, int positionSteps)
        {
            Internals.Physics_SetSolverIterations(scene.Ptr, velocitySteps, positionSteps);
        }

        public static int GetVelocitySteps(Entity source)
        {
            return Internals.Physics_GetVelocitySteps(source.ScenePtr);
        }

        public static int GetPositionSteps(Entity source)
        {
            return Internals.Physics_GetPositionSteps(source.ScenePtr);
        }

        private static bool RaycastInternal(ulong scenePtr, Vector3f origin, Vector3f direction, float maxDistance, out RaycastHit hit, ulong ignoreEntity)
        {
            hit = new RaycastHit();
            ulong hitEntity = 0;
            float hitPx = 0, hitPy = 0, hitPz = 0;
            float hitNx = 0, hitNy = 0, hitNz = 0;
            float hitDist = 0;
            bool result = Internals.Physics_Raycast(scenePtr,
                origin.X, origin.Y, origin.Z,
                direction.X, direction.Y, direction.Z, maxDistance,
                ignoreEntity,
                out hitEntity, out hitPx, out hitPy, out hitPz,
                out hitNx, out hitNy, out hitNz, out hitDist);
            if (result)
            {
                hit.Entity = new Entity(scenePtr, hitEntity);
                hit.Point = new Vector3f(hitPx, hitPy, hitPz);
                hit.Normal = new Vector3f(hitNx, hitNy, hitNz);
                hit.Distance = hitDist;
            }
            return result;
        }

        private static Entity[] OverlapBoxInternal(ulong scenePtr, Vector3f center, Vector3f halfExtents)
        {
            ulong[] ids = Internals.Physics_OverlapBox(scenePtr,
                center.X, center.Y, center.Z,
                halfExtents.X, halfExtents.Y, halfExtents.Z);
            Entity[] entities = new Entity[ids.Length];
            for (int i = 0; i < ids.Length; i++)
            {
                entities[i] = new Entity(scenePtr, ids[i]);
            }
            return entities;
        }

        private static Entity[] OverlapSphereInternal(ulong scenePtr, Vector3f center, float radius)
        {
            ulong[] ids = Internals.Physics_OverlapSphere(scenePtr,
                center.X, center.Y, center.Z, radius);
            Entity[] entities = new Entity[ids.Length];
            for (int i = 0; i < ids.Length; i++)
            {
                entities[i] = new Entity(scenePtr, ids[i]);
            }
            return entities;
        }
    }
}