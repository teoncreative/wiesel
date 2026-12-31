namespace WieselEngine
{
    public enum ProjectionMode : int
    {
        Perspective = 0,
        Orthographic = 1
    }

    public class CameraComponent : Component
    {

        public CameraComponent(Entity entity) : base(entity) { }

        public ProjectionMode Projection
        {
            get { return (ProjectionMode)Internals.Camera_GetProjectionMode(entity.ScenePtr, entity.Id); }
            set { Internals.Camera_SetProjectionMode(entity.ScenePtr, entity.Id, (int)value); }
        }

        public float FieldOfView
        {
            get { return Internals.Camera_GetFOV(entity.ScenePtr, entity.Id); }
            set { Internals.Camera_SetFOV(entity.ScenePtr, entity.Id, value); }
        }

        public float OrthoSize
        {
            get { return Internals.Camera_GetOrthoSize(entity.ScenePtr, entity.Id); }
            set { Internals.Camera_SetOrthoSize(entity.ScenePtr, entity.Id, value); }
        }

        public float NearPlane
        {
            get { return Internals.Camera_GetNearPlane(entity.ScenePtr, entity.Id); }
            set { Internals.Camera_SetNearPlane(entity.ScenePtr, entity.Id, value); }
        }

        public float FarPlane
        {
            get { return Internals.Camera_GetFarPlane(entity.ScenePtr, entity.Id); }
            set { Internals.Camera_SetFarPlane(entity.ScenePtr, entity.Id, value); }
        }

        public bool Enabled
        {
            get { return Internals.Camera_GetEnabled(entity.ScenePtr, entity.Id); }
            set { Internals.Camera_SetEnabled(entity.ScenePtr, entity.Id, value); }
        }

        /// <summary>
        /// The part of the window this camera fills, as shares of it: X and Y
        /// of its top left corner, Z its width and W its height.
        /// </summary>
        /// <remarks>
        /// (0, 0, 1, 1) is all of it. Several enabled cameras next to each
        /// other make a split screen. A canvas in the mode ScreenSpaceCamera
        /// lies over the view of its camera.
        /// </remarks>
        public Vector4f View
        {
            get
            {
                Internals.Camera_GetView(entity.ScenePtr, entity.Id,
                    out float x, out float y, out float width, out float height);
                return new Vector4f(x, y, width, height);
            }
            set { SetView(value.X, value.Y, value.Z, value.W); }
        }

        /// <summary>
        /// Sets <see cref="View"/>.
        /// </summary>
        public void SetView(float x, float y, float width, float height)
        {
            Internals.Camera_SetView(entity.ScenePtr, entity.Id, x, y, width, height);
        }

        public Vector4f BackgroundColor
        {
            get
            {
                return new Vector4f(
                    Internals.Camera_GetBgColorR(entity.ScenePtr, entity.Id),
                    Internals.Camera_GetBgColorG(entity.ScenePtr, entity.Id),
                    Internals.Camera_GetBgColorB(entity.ScenePtr, entity.Id),
                    Internals.Camera_GetBgColorA(entity.ScenePtr, entity.Id));
            }
            set
            {
                Internals.Camera_SetBgColorR(entity.ScenePtr, entity.Id, value.X);
                Internals.Camera_SetBgColorG(entity.ScenePtr, entity.Id, value.Y);
                Internals.Camera_SetBgColorB(entity.ScenePtr, entity.Id, value.Z);
                Internals.Camera_SetBgColorA(entity.ScenePtr, entity.Id, value.W);
            }
        }

        /// <summary>
        /// The world ray this camera sees through a point on screen, starting
        /// on its near plane.
        /// </summary>
        /// <remarks>
        /// The point is in the pixels <see cref="Input.MousePosition"/>
        /// reports, so <c>ScreenPointToRay(Input.MousePosition)</c> is the ray
        /// under the cursor, in the editor's game view as well as in a built
        /// game. Works for both projections. Uses the camera's transform
        /// as of the last frame, the picture the cursor is over.
        /// </remarks>
        public Ray ScreenPointToRay(Vector2f screenPoint)
        {
            Internals.Camera_ScreenPointToRay(entity.ScenePtr, entity.Id, screenPoint.X, screenPoint.Y,
                out float ox, out float oy, out float oz, out float dx, out float dy, out float dz);
            return new Ray(new Vector3f(ox, oy, oz), new Vector3f(dx, dy, dz));
        }

        /// <summary>
        /// The same for a point of the view itself: (0, 0) is its top left
        /// corner, (1, 1) its bottom right.
        /// </summary>
        public Ray ViewportPointToRay(Vector2f viewPoint)
        {
            Internals.Camera_ViewPointToRay(entity.ScenePtr, entity.Id, viewPoint.X, viewPoint.Y,
                out float ox, out float oy, out float oz, out float dx, out float dy, out float dz);
            return new Ray(new Vector3f(ox, oy, oz), new Vector3f(dx, dy, dz));
        }

        /// <summary>
        /// Where a world position shows on screen. X and Y are pixels as in
        /// <see cref="ScreenPointToRay"/>; Z is the distance in front of the
        /// camera, negative when the position is behind it.
        /// </summary>
        public Vector3f WorldToScreenPoint(Vector3f world)
        {
            Internals.Camera_WorldToScreenPoint(entity.ScenePtr, entity.Id, world.X, world.Y, world.Z,
                out float x, out float y, out float depth);
            return new Vector3f(x, y, depth);
        }
    }
}