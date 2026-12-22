namespace WieselEngine
{
    /// <summary>
    /// A half line in world space: a start point and a direction.
    /// </summary>
    public struct Ray
    {
        public Vector3f Origin;
        /// <summary>Normalized.</summary>
        public Vector3f Direction;

        public Ray(Vector3f origin, Vector3f direction)
        {
            Origin = origin;
            Direction = direction;
        }

        public Vector3f GetPoint(float distance)
        {
            return Origin + Direction * distance;
        }

        /// <summary>
        /// Where the ray meets a plane. False when it runs parallel to the
        /// plane or the plane is behind its origin.
        /// </summary>
        /// <remarks>
        /// With <see cref="CameraComponent.ScreenPointToRay"/> this gives the
        /// ground position under the cursor:
        /// <c>ray.IntersectPlane(new Vector3f(), Vector3f.Up, out var hit)</c>.
        /// </remarks>
        public bool IntersectPlane(Vector3f planePoint, Vector3f planeNormal, out Vector3f hit)
        {
            hit = Origin;
            float facing = Vector3f.Dot(planeNormal, Direction);
            if (Mathf.Abs(facing) < 1e-6f)
            {
                return false;
            }
            float distance = Vector3f.Dot(planePoint - Origin, planeNormal) / facing;
            if (distance < 0)
            {
                return false;
            }
            hit = GetPoint(distance);
            return true;
        }
    }
}
