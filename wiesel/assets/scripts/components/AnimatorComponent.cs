namespace WieselEngine
{
    public class AnimatorComponent : Component
    {
        public AnimatorComponent(Entity entity) : base(entity) { }

        public bool IsPlaying
        {
            get { return Internals.Animator_GetIsPlaying(entity.ScenePtr, entity.Id); }
            set { Internals.Animator_SetIsPlaying(entity.ScenePtr, entity.Id, value); }
        }

        /// <summary>1 plays at the speed of the controller, 0 stands still.</summary>
        public float Speed
        {
            get { return Internals.Animator_GetSpeed(entity.ScenePtr, entity.Id); }
            set { Internals.Animator_SetSpeed(entity.ScenePtr, entity.Id, value); }
        }

        /// <summary>The state the first layer of the controller is in.</summary>
        public string CurrentState
        {
            get { return GetState(null); }
        }

        /// <summary>The state a layer is in, the first layer for null.</summary>
        public string GetState(string layer)
        {
            return Internals.Animator_GetState(entity.ScenePtr, entity.Id, layer);
        }

        /// <summary>
        /// How many times a layer has played the motion of its state. From 1
        /// on a motion that does not loop is over.
        /// </summary>
        public float GetStateTime(string layer = null)
        {
            return Internals.Animator_GetStateTime(entity.ScenePtr, entity.Id, layer);
        }

        /// <summary>
        /// Goes to a state within <paramref name="blend"/> seconds. Without a
        /// layer it is the first one that has a state of that name.
        /// </summary>
        public void Play(string stateName, float blend = 0.0f, string layer = null)
        {
            Internals.Animator_Play(entity.ScenePtr, entity.Id, stateName, blend, layer);
        }

        public void SetBool(string name, bool value)
        {
            Internals.Animator_SetBool(entity.ScenePtr, entity.Id, name, value);
        }

        public bool GetBool(string name)
        {
            return Internals.Animator_GetBool(entity.ScenePtr, entity.Id, name);
        }

        public void SetInt(string name, int value)
        {
            Internals.Animator_SetInt(entity.ScenePtr, entity.Id, name, value);
        }

        public int GetInt(string name)
        {
            return Internals.Animator_GetInt(entity.ScenePtr, entity.Id, name);
        }

        public void SetFloat(string name, float value)
        {
            Internals.Animator_SetFloat(entity.ScenePtr, entity.Id, name, value);
        }

        public float GetFloat(string name)
        {
            return Internals.Animator_GetFloat(entity.ScenePtr, entity.Id, name);
        }

        public void SetTrigger(string name)
        {
            Internals.Animator_SetTrigger(entity.ScenePtr, entity.Id, name);
        }

        /// <summary>
        /// The number the bone calls below take for a bone, or -1 when the
        /// model has no bone of that name or is still loading. Look it up
        /// once and keep it: it stays the same for as long as the rig keeps
        /// its model.
        /// </summary>
        public int GetBoneIndex(string boneName)
        {
            return Internals.Animator_GetBoneIndex(entity.ScenePtr, entity.Id, boneName);
        }

        /// <summary>
        /// Turns a bone further than the animation leaves it, by Euler
        /// angles in degrees in the bone's own space. Everything below the
        /// bone follows and keeps its own animated motion.
        /// </summary>
        /// <remarks>
        /// The rotation stays until it is set again or cleared, and applies
        /// with a clip playing or without. A weight of 0 leaves the bone as
        /// animated, 1 applies the whole rotation. Bone indices and the
        /// rotations set with them belong to the model the rig has. When it
        /// gets another, or its model is loaded again, the rotations are
        /// dropped and the indices have to be looked up again.
        /// </remarks>
        public void SetBoneRotation(int bone, Vector3f eulerDegrees, float weight = 1.0f)
        {
            Internals.Animator_SetBoneRotation(entity.ScenePtr, entity.Id, bone,
                eulerDegrees.X, eulerDegrees.Y, eulerDegrees.Z, weight);
        }

        /// <summary>
        /// The same for several bones in one call. <paramref name="eulerDegrees"/>
        /// holds three angles per bone; <paramref name="weights"/> one weight
        /// per bone, or null for full weight. Reuse the arrays between frames
        /// to pose a rig without allocating.
        /// </summary>
        public void SetBoneRotations(int[] bones, float[] eulerDegrees, float[] weights = null)
        {
            Internals.Animator_SetBoneRotations(entity.ScenePtr, entity.Id, bones, eulerDegrees, weights);
        }

        /// <summary>Puts a bone back to what the animation gives it.</summary>
        public void ClearBoneRotation(int bone)
        {
            if (bone >= 0)
            {
                Internals.Animator_ClearBoneRotation(entity.ScenePtr, entity.Id, bone);
            }
        }

        /// <summary>Puts every bone back to what the animation gives it.</summary>
        public void ClearBoneRotations()
        {
            Internals.Animator_ClearBoneRotation(entity.ScenePtr, entity.Id, -1);
        }

        /// <summary>
        /// Bends an arm or a leg so that a hand or foot gets to a place in
        /// the world, or as close as the limb is long.
        /// </summary>
        /// <remarks>
        /// <paramref name="name"/> is a Reach constraint of the controller,
        /// whose settings are used then, or a bone with two bones above it.
        /// The target stays until it is set again or cleared.
        /// </remarks>
        public void SetReachTarget(string name, Vector3f position, float weight = 1.0f)
        {
            Internals.Animator_SetReachTarget(entity.ScenePtr, entity.Id, name,
                position.X, position.Y, position.Z, 0, 0, 0, false, weight);
        }

        /// <summary>The same, and turns the hand or foot like the pose.</summary>
        public void SetReachTarget(string name, Pose pose, float weight = 1.0f)
        {
            Internals.Animator_SetReachTarget(entity.ScenePtr, entity.Id, name,
                pose.Position.X, pose.Position.Y, pose.Position.Z,
                pose.Rotation.X, pose.Rotation.Y, pose.Rotation.Z, true, weight);
        }

        /// <summary>Lets go of a target, or of all of them for null.</summary>
        public void ClearReachTarget(string name = null)
        {
            Internals.Animator_ClearReachTarget(entity.ScenePtr, entity.Id, name);
        }

        /// <summary>
        /// World pose of a bone, or of any other named node of the animated
        /// model, with the bone rotations set here applied.
        /// </summary>
        /// <remarks>
        /// Animation runs after <see cref="MonoBehavior.OnUpdate"/>, so
        /// there this is last frame's pose. In
        /// <see cref="MonoBehavior.OnLateUpdate"/> it is this frame's.
        /// False until the animation has run once or when the model has no
        /// node of that name.
        /// </remarks>
        public bool TryGetBonePose(string boneName, out Pose pose)
        {
            float[] values = new float[12];
            bool found = Internals.Entity_GetModelNodePose(entity.ScenePtr, entity.Id, boneName, values);
            pose = Pose.FromFloats(values);
            return found;
        }
    }
}
