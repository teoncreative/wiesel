using System.Runtime.CompilerServices;

namespace WieselEngine
{
    internal class Internals
    {
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public extern static float Input_GetAxis(string axis);

        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public extern static bool Input_GetKey(string key);

        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public extern static bool Input_GetKeyDown(string key);

        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public extern static bool Input_GetKeyUp(string key);

        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public extern static bool Input_IsKeyHeld(int key);

        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public extern static string Input_GetKeyName(int key);

        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public extern static string Input_GetClipboard();

        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public extern static void Input_SetClipboard(string text);

        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public extern static void Input_SetCursorMode(ushort cursorMode);

        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public extern static ushort Input_GetCursorMode();

        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public extern static object Behavior_GetComponent(ulong scenePtr, ulong entityId, string name);

        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public extern static bool Behavior_HasComponent(ulong scenePtr, ulong entityId, string name);

        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void TransformComponent_SetPositionX(ulong scenePtr, ulong entityId, float x);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void TransformComponent_SetPositionY(ulong scenePtr, ulong entityId, float y);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void TransformComponent_SetPositionZ(ulong scenePtr, ulong entityId, float z);

        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float TransformComponent_GetPositionX(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float TransformComponent_GetPositionY(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float TransformComponent_GetPositionZ(ulong scenePtr, ulong entityId);

        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void TransformComponent_SetRotationX(ulong scenePtr, ulong entityId, float x);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void TransformComponent_SetRotationY(ulong scenePtr, ulong entityId, float y);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void TransformComponent_SetRotationZ(ulong scenePtr, ulong entityId, float z);

        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float TransformComponent_GetRotationX(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float TransformComponent_GetRotationY(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float TransformComponent_GetRotationZ(ulong scenePtr, ulong entityId);

        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void TransformComponent_SetScaleX(ulong scenePtr, ulong entityId, float x);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void TransformComponent_SetScaleY(ulong scenePtr, ulong entityId, float y);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void TransformComponent_SetScaleZ(ulong scenePtr, ulong entityId, float z);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void TransformComponent_SetPosition(ulong scenePtr, ulong entityId, float x, float y, float z);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void TransformComponent_SetRotation(ulong scenePtr, ulong entityId, float x, float y, float z);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void TransformComponent_SetScale(ulong scenePtr, ulong entityId, float x, float y, float z);

        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float TransformComponent_GetScaleX(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float TransformComponent_GetScaleY(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float TransformComponent_GetScaleZ(ulong scenePtr, ulong entityId);

        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern Vector3f TransformComponent_GetForward(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern Vector3f TransformComponent_GetBackward(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern Vector3f TransformComponent_GetLeft(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern Vector3f TransformComponent_GetRight(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern Vector3f TransformComponent_GetUp(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern Vector3f TransformComponent_GetDown(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern Vector3f TransformComponent_GetWorldPosition(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern Vector3f TransformComponent_GetWorldScale(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern Vector3f TransformComponent_LocalToWorldDirection(ulong scenePtr, ulong entityId, float x, float y, float z);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern Vector3f TransformComponent_WorldToLocalDirection(ulong scenePtr, ulong entityId, float x, float y, float z);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern Vector3f TransformComponent_LocalToWorldPoint(ulong scenePtr, ulong entityId, float x, float y, float z);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern Vector3f TransformComponent_WorldToLocalPoint(ulong scenePtr, ulong entityId, float x, float y, float z);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void TransformComponent_Translate(ulong scenePtr, ulong entityId, float x, float y, float z, int space);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void TransformComponent_Rotate(ulong scenePtr, ulong entityId, float x, float y, float z, float degrees, int space);

        // BoxColliderComponent
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float BoxCollider_GetOffsetX(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float BoxCollider_GetOffsetY(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float BoxCollider_GetOffsetZ(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void BoxCollider_SetOffsetX(ulong scenePtr, ulong entityId, float x);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void BoxCollider_SetOffsetY(ulong scenePtr, ulong entityId, float y);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void BoxCollider_SetOffsetZ(ulong scenePtr, ulong entityId, float z);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float BoxCollider_GetHalfExtentsX(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float BoxCollider_GetHalfExtentsY(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float BoxCollider_GetHalfExtentsZ(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void BoxCollider_SetHalfExtentsX(ulong scenePtr, ulong entityId, float x);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void BoxCollider_SetHalfExtentsY(ulong scenePtr, ulong entityId, float y);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void BoxCollider_SetHalfExtentsZ(ulong scenePtr, ulong entityId, float z);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool BoxCollider_GetIsTrigger(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void BoxCollider_SetIsTrigger(ulong scenePtr, ulong entityId, bool value);

        // SphereColliderComponent
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float SphereCollider_GetOffsetX(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float SphereCollider_GetOffsetY(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float SphereCollider_GetOffsetZ(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void SphereCollider_SetOffsetX(ulong scenePtr, ulong entityId, float x);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void SphereCollider_SetOffsetY(ulong scenePtr, ulong entityId, float y);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void SphereCollider_SetOffsetZ(ulong scenePtr, ulong entityId, float z);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float SphereCollider_GetRadius(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void SphereCollider_SetRadius(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool SphereCollider_GetIsTrigger(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void SphereCollider_SetIsTrigger(ulong scenePtr, ulong entityId, bool value);

        // CapsuleColliderComponent
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float CapsuleCollider_GetOffsetX(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float CapsuleCollider_GetOffsetY(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float CapsuleCollider_GetOffsetZ(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void CapsuleCollider_SetOffsetX(ulong scenePtr, ulong entityId, float x);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void CapsuleCollider_SetOffsetY(ulong scenePtr, ulong entityId, float y);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void CapsuleCollider_SetOffsetZ(ulong scenePtr, ulong entityId, float z);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float CapsuleCollider_GetRadius(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void CapsuleCollider_SetRadius(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float CapsuleCollider_GetHeight(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void CapsuleCollider_SetHeight(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int CapsuleCollider_GetAxis(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void CapsuleCollider_SetAxis(ulong scenePtr, ulong entityId, int value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool CapsuleCollider_GetIsTrigger(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void CapsuleCollider_SetIsTrigger(ulong scenePtr, ulong entityId, bool value);

        // CharacterControllerComponent
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void CharacterController_Move(ulong scenePtr, ulong entityId, float x, float y, float z);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void CharacterController_Jump(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool CharacterController_GetIsGrounded(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern ulong CharacterController_GetGroundEntity(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float CharacterController_GetGroundNormalX(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float CharacterController_GetGroundNormalY(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float CharacterController_GetGroundNormalZ(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float CharacterController_GetMaxSpeed(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void CharacterController_SetMaxSpeed(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float CharacterController_GetAcceleration(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void CharacterController_SetAcceleration(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float CharacterController_GetAirAcceleration(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void CharacterController_SetAirAcceleration(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float CharacterController_GetJumpSpeed(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void CharacterController_SetJumpSpeed(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float CharacterController_GetUprightStiffness(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void CharacterController_SetUprightStiffness(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float CharacterController_GetUprightDamping(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void CharacterController_SetUprightDamping(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float CharacterController_GetGroundCheckDistance(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void CharacterController_SetGroundCheckDistance(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float CharacterController_GetMaxSlopeDegrees(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void CharacterController_SetMaxSlopeDegrees(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool CharacterController_GetInheritPlatformVelocity(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void CharacterController_SetInheritPlatformVelocity(ulong scenePtr, ulong entityId, bool value);

        // ConstraintComponent
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int Constraint_GetType(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Constraint_SetType(ulong scenePtr, ulong entityId, int value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern ulong Constraint_GetTarget(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Constraint_SetTarget(ulong scenePtr, ulong entityId, ulong targetId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Constraint_SetAnchorA(ulong scenePtr, ulong entityId, float x, float y, float z);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Constraint_GetAnchorAX(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Constraint_GetAnchorAY(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Constraint_GetAnchorAZ(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Constraint_SetAnchorB(ulong scenePtr, ulong entityId, float x, float y, float z);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Constraint_GetAnchorBX(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Constraint_GetAnchorBY(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Constraint_GetAnchorBZ(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Constraint_SetAxis(ulong scenePtr, ulong entityId, float x, float y, float z);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Constraint_GetAxisX(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Constraint_GetAxisY(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Constraint_GetAxisZ(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Constraint_GetMinDistance(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Constraint_SetMinDistance(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Constraint_GetMaxDistance(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Constraint_SetMaxDistance(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Constraint_GetLimitMin(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Constraint_SetLimitMin(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Constraint_GetLimitMax(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Constraint_SetLimitMax(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Constraint_GetSpringFrequency(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Constraint_SetSpringFrequency(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Constraint_GetSpringDamping(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Constraint_SetSpringDamping(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Constraint_GetBreakForce(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Constraint_SetBreakForce(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Constraint_GetEnabled(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Constraint_SetEnabled(ulong scenePtr, ulong entityId, bool value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Constraint_GetIsBroken(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Constraint_Reset(ulong scenePtr, ulong entityId);

        // RigidBodyComponent
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int RigidBody_GetType(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void RigidBody_SetType(ulong scenePtr, ulong entityId, int value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float RigidBody_GetMass(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void RigidBody_SetMass(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float RigidBody_GetLinearVelocityX(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float RigidBody_GetLinearVelocityY(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float RigidBody_GetLinearVelocityZ(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void RigidBody_SetLinearVelocity(ulong scenePtr, ulong entityId, float x, float y, float z);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float RigidBody_GetAngularVelocityX(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float RigidBody_GetAngularVelocityY(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float RigidBody_GetAngularVelocityZ(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void RigidBody_SetAngularVelocity(ulong scenePtr, ulong entityId, float x, float y, float z);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float RigidBody_GetFriction(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void RigidBody_SetFriction(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float RigidBody_GetRestitution(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void RigidBody_SetRestitution(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float RigidBody_GetLinearDamping(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void RigidBody_SetLinearDamping(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float RigidBody_GetAngularDamping(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void RigidBody_SetAngularDamping(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void RigidBody_AddForce(ulong scenePtr, ulong entityId, float x, float y, float z);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void RigidBody_AddImpulse(ulong scenePtr, ulong entityId, float x, float y, float z);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void RigidBody_AddForceAtPosition(ulong scenePtr, ulong entityId, float x, float y, float z, float px, float py, float pz);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void RigidBody_AddImpulseAtPosition(ulong scenePtr, ulong entityId, float x, float y, float z, float px, float py, float pz);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void RigidBody_AddTorque(ulong scenePtr, ulong entityId, float x, float y, float z);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int RigidBody_GetMotionQuality(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void RigidBody_SetMotionQuality(ulong scenePtr, ulong entityId, int value);

        // Physics queries
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Physics_Raycast(ulong scenePtr,
            float ox, float oy, float oz,
            float dx, float dy, float dz, float maxDist,
            ulong ignoreEntity,
            out ulong hitEntity,
            out float hitPx, out float hitPy, out float hitPz,
            out float hitNx, out float hitNy, out float hitNz,
            out float hitDist);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern ulong[] Physics_OverlapBox(ulong scenePtr, float cx, float cy, float cz, float hx, float hy, float hz);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern ulong[] Physics_OverlapSphere(ulong scenePtr, float cx, float cy, float cz, float radius);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Physics_GetFixedTimeStep(ulong scenePtr);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Physics_SetFixedTimeStep(ulong scenePtr, float step);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int Physics_GetMaxStepsPerFrame(ulong scenePtr);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Physics_SetMaxStepsPerFrame(ulong scenePtr, int steps);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Physics_SetSolverIterations(ulong scenePtr, int velocitySteps, int positionSteps);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int Physics_GetVelocitySteps(ulong scenePtr);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int Physics_GetPositionSteps(ulong scenePtr);

        // RectangleTransformComponent
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float RectTransform_GetPositionX(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float RectTransform_GetPositionY(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void RectTransform_SetPositionX(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void RectTransform_SetPositionY(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float RectTransform_GetRotation(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void RectTransform_SetRotation(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float RectTransform_GetSizeX(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float RectTransform_GetSizeY(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void RectTransform_SetSizeX(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void RectTransform_SetSizeY(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float RectTransform_GetScaleX(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float RectTransform_GetScaleY(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void RectTransform_SetScaleX(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void RectTransform_SetScaleY(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int RectTransform_GetAnchor(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void RectTransform_SetAnchor(ulong scenePtr, ulong entityId, int v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int RectTransform_GetPivot(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void RectTransform_SetPivot(ulong scenePtr, ulong entityId, int v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int RectTransform_GetSizeModeX(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void RectTransform_SetSizeModeX(ulong scenePtr, ulong entityId, int v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int RectTransform_GetSizeModeY(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void RectTransform_SetSizeModeY(ulong scenePtr, ulong entityId, int v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float RectTransform_GetPaddingLeft(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float RectTransform_GetPaddingTop(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float RectTransform_GetPaddingRight(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float RectTransform_GetPaddingBottom(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void RectTransform_SetPaddingLeft(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void RectTransform_SetPaddingTop(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void RectTransform_SetPaddingRight(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void RectTransform_SetPaddingBottom(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float RectTransform_GetComputedPositionX(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float RectTransform_GetComputedPositionY(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float RectTransform_GetComputedSizeX(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float RectTransform_GetComputedSizeY(ulong scenePtr, ulong entityId);

        // CanvasComponent
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int Canvas_GetDirection(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Canvas_SetDirection(ulong scenePtr, ulong entityId, int v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int Canvas_GetAlignment(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Canvas_SetAlignment(ulong scenePtr, ulong entityId, int v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Canvas_GetSpacing(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Canvas_SetSpacing(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int Canvas_GetSortOrder(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Canvas_SetSortOrder(ulong scenePtr, ulong entityId, int v);

        // AnimatorComponent
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Animator_SetBool(ulong scenePtr, ulong entityId, string name, bool value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Animator_SetInt(ulong scenePtr, ulong entityId, string name, int value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Animator_SetFloat(ulong scenePtr, ulong entityId, string name, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Animator_SetTrigger(ulong scenePtr, ulong entityId, string name);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int Animator_GetBoneIndex(ulong scenePtr, ulong entityId, string boneName);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Animator_SetBoneRotation(ulong scenePtr, ulong entityId, int bone, float x, float y, float z, float weight);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Animator_SetBoneRotations(ulong scenePtr, ulong entityId, int[] bones, float[] angles, float[] weights);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Animator_ClearBoneRotation(ulong scenePtr, ulong entityId, int bone);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Animator_GetBool(ulong scenePtr, ulong entityId, string name);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int Animator_GetInt(ulong scenePtr, ulong entityId, string name);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Animator_GetFloat(ulong scenePtr, ulong entityId, string name);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Animator_Play(ulong scenePtr, ulong entityId, string stateName, float blend, string layer);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Animator_GetSpeed(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Animator_SetSpeed(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern string Animator_GetState(ulong scenePtr, ulong entityId, string layer);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Animator_GetStateTime(ulong scenePtr, ulong entityId, string layer);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Animator_SetReachTarget(ulong scenePtr, ulong entityId, string name, float x, float y, float z, float pitch, float yaw, float roll, bool turns, float weight);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Animator_ClearReachTarget(ulong scenePtr, ulong entityId, string name);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern string BoneAttachment_GetBone(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void BoneAttachment_SetBone(ulong scenePtr, ulong entityId, string bone);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Animator_GetIsPlaying(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Animator_SetIsPlaying(ulong scenePtr, ulong entityId, bool value);


        // SceneManager
        // Synchronous scene loading
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void SceneManager_LoadScene(string scene, int mode);

        // Async scene loading (queued for next frame)
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void SceneManager_LoadSceneAsync(string scene, int mode);

        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void SceneManager_LoadSceneWithLoading(string targetScene, string loadingScene);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float SceneManager_GetLoadProgress();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int SceneManager_GetPendingAssetLoads();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool SceneManager_IsSceneReady();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void SceneManager_ActivateLoadedScene();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void SceneManager_UnloadScene(ulong scenePtr);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int SceneManager_GetLoadedSceneCount();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern ulong SceneManager_GetLoadedScene(int index);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern ulong SceneManager_FindScene(string scene);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern Entity SceneManager_MoveEntityToScene(ulong scenePtr, ulong entityId, ulong targetScenePtr, bool moveChildren);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern string Scene_GetName(ulong scenePtr);

        // Prefab
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern Entity Prefab_Instantiate(ulong scenePtr, string assetHandle);

        // Time
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Time_GetDeltaTime();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Time_GetTimeScale();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Time_SetTimeScale(float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Time_GetElapsedTime();

        // Scene
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern Entity Scene_CreateEntity(ulong scenePtr, string name);

        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern Entity Scene_FindEntity(ulong scenePtr, string name);

        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Scene_DestroyEntity(ulong scenePtr, ulong entityId);

        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern string Scene_GetSkybox(ulong scenePtr);

        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Scene_SetSkybox(ulong scenePtr, string handle);

        // index: see SceneFog.cs and FogVolumeComponent.cs
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Scene_GetFogNumber(ulong scenePtr, int index);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Scene_SetFogNumber(ulong scenePtr, int index, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Scene_GetFogVector(ulong scenePtr, int index, out float x, out float y, out float z);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Scene_SetFogVector(ulong scenePtr, int index, float x, float y, float z);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool FogVolume_GetEnabled(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void FogVolume_SetEnabled(ulong scenePtr, ulong entityId, bool v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float FogVolume_GetNumber(ulong scenePtr, ulong entityId, int index);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void FogVolume_SetNumber(ulong scenePtr, ulong entityId, int index, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void FogVolume_GetVector(ulong scenePtr, ulong entityId, int index,
            out float x, out float y, out float z);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void FogVolume_SetVector(ulong scenePtr, ulong entityId, int index,
            float x, float y, float z);

        // CameraComponent
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int Camera_GetProjectionMode(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Camera_SetProjectionMode(ulong scenePtr, ulong entityId, int mode);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Camera_GetFOV(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Camera_SetFOV(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Camera_GetOrthoSize(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Camera_SetOrthoSize(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Camera_GetNearPlane(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Camera_SetNearPlane(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Camera_GetFarPlane(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Camera_SetFarPlane(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Camera_GetEnabled(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Camera_ViewPointToRay(ulong scenePtr, ulong entityId, float u, float v,
            out float ox, out float oy, out float oz, out float dx, out float dy, out float dz);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Camera_ScreenPointToRay(ulong scenePtr, ulong entityId, float x, float y,
            out float ox, out float oy, out float oz, out float dx, out float dy, out float dz);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Camera_WorldToScreenPoint(ulong scenePtr, ulong entityId, float wx, float wy, float wz,
            out float x, out float y, out float depth);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Camera_SetEnabled(ulong scenePtr, ulong entityId, bool v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Camera_GetView(ulong scenePtr, ulong entityId, out float x, out float y,
            out float width, out float height);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Camera_SetView(ulong scenePtr, ulong entityId, float x, float y,
            float width, float height);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Camera_GetBgColorR(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Camera_GetBgColorG(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Camera_GetBgColorB(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Camera_GetBgColorA(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Camera_SetBgColorR(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Camera_SetBgColorG(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Camera_SetBgColorB(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Camera_SetBgColorA(ulong scenePtr, ulong entityId, float v);

        // SpriteRendererComponent
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool SpriteRenderer_GetFlipX(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void SpriteRenderer_SetFlipX(ulong scenePtr, ulong entityId, bool value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool SpriteRenderer_GetFlipY(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void SpriteRenderer_SetFlipY(ulong scenePtr, ulong entityId, bool value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float SpriteRenderer_GetTintR(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float SpriteRenderer_GetTintG(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float SpriteRenderer_GetTintB(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float SpriteRenderer_GetTintA(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void SpriteRenderer_SetTintR(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void SpriteRenderer_SetTintG(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void SpriteRenderer_SetTintB(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void SpriteRenderer_SetTintA(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int SpriteRenderer_GetSortLayer(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void SpriteRenderer_SetSortLayer(ulong scenePtr, ulong entityId, int value);

        // BillboardRendererComponent
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float BillboardRenderer_GetSizeX(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float BillboardRenderer_GetSizeY(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void BillboardRenderer_SetSizeX(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void BillboardRenderer_SetSizeY(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float BillboardRenderer_GetMinSize(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void BillboardRenderer_SetMinSize(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float BillboardRenderer_GetMaxSize(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void BillboardRenderer_SetMaxSize(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float BillboardRenderer_GetPivotX(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float BillboardRenderer_GetPivotY(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void BillboardRenderer_SetPivotX(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void BillboardRenderer_SetPivotY(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float BillboardRenderer_GetTintR(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float BillboardRenderer_GetTintG(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float BillboardRenderer_GetTintB(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float BillboardRenderer_GetTintA(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void BillboardRenderer_SetTintR(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void BillboardRenderer_SetTintG(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void BillboardRenderer_SetTintB(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void BillboardRenderer_SetTintA(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int BillboardRenderer_GetSortLayer(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void BillboardRenderer_SetSortLayer(ulong scenePtr, ulong entityId, int value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int BillboardRenderer_GetOcclusion(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void BillboardRenderer_SetOcclusion(ulong scenePtr, ulong entityId, int value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float BillboardRenderer_GetOccludedAlpha(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void BillboardRenderer_SetOccludedAlpha(ulong scenePtr, ulong entityId, float value);

        // MeshRendererComponent and SkinnedMeshRendererComponent
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool MeshRenderer_GetEnabled(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void MeshRenderer_SetEnabled(ulong scenePtr, ulong entityId, bool v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool MeshRenderer_GetShadows(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void MeshRenderer_SetShadows(ulong scenePtr, ulong entityId, bool v);
        // property: 0 tint, 1 shader params
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void MeshRenderer_GetOverride(ulong scenePtr, ulong entityId, int property,
            out float x, out float y, out float z, out float w);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void MeshRenderer_SetOverride(ulong scenePtr, ulong entityId, int property,
            float x, float y, float z, float w);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void MeshRenderer_ClearOverride(ulong scenePtr, ulong entityId, int property);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void MeshRenderer_SetMaterial(ulong scenePtr, ulong entityId, string materialHandle);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int MeshRenderer_GetMeshIndex(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void MeshRenderer_SetMesh(ulong scenePtr, ulong entityId, string modelHandle,
            int meshIndex, bool keepMaterial);

        // LineRendererComponent. flag: 0 enabled, 1 world space, 2 loop
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool LineRenderer_GetFlag(ulong scenePtr, ulong entityId, int flag);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void LineRenderer_SetFlag(ulong scenePtr, ulong entityId, int flag, bool v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float LineRenderer_GetWidth(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void LineRenderer_SetWidth(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float LineRenderer_GetGlow(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void LineRenderer_SetGlow(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void LineRenderer_SetTint(ulong scenePtr, ulong entityId,
            float r, float g, float b, float a);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int LineRenderer_GetPointCount(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void LineRenderer_GetPoint(ulong scenePtr, ulong entityId, int index,
            out float x, out float y, out float z);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void LineRenderer_SetPoint(ulong scenePtr, ulong entityId, int index,
            float x, float y, float z);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void LineRenderer_SetPoints(ulong scenePtr, ulong entityId, float[] xyz);

        // ParticleEmitterComponent
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void ParticleEmitter_Play(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void ParticleEmitter_Pause(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void ParticleEmitter_Stop(ulong scenePtr, ulong entityId, bool clear);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void ParticleEmitter_Clear(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void ParticleEmitter_Restart(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void ParticleEmitter_Emit(ulong scenePtr, ulong entityId, int count,
            bool hasPosition, float px, float py, float pz,
            bool hasDirection, float dx, float dy, float dz,
            float vx, float vy, float vz,
            float sizeScale, float speedScale, float lifetimeScale,
            float r, float g, float b, float a);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool ParticleEmitter_GetIsEmitting(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool ParticleEmitter_GetIsPaused(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool ParticleEmitter_GetIsAlive(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int ParticleEmitter_GetParticleCount(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern string ParticleEmitter_GetEffect(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void ParticleEmitter_SetEffect(ulong scenePtr, ulong entityId, string handle);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool ParticleEmitter_GetPlayOnStart(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void ParticleEmitter_SetPlayOnStart(ulong scenePtr, ulong entityId, bool value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float ParticleEmitter_GetRateScale(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void ParticleEmitter_SetRateScale(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float ParticleEmitter_GetTintR(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float ParticleEmitter_GetTintG(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float ParticleEmitter_GetTintB(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float ParticleEmitter_GetTintA(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void ParticleEmitter_SetTint(ulong scenePtr, ulong entityId, float r, float g, float b, float a);

        // Particles
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Particles_PlayAt(ulong scenePtr, string effectHandle,
            float px, float py, float pz, float dx, float dy, float dz);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Particles_EmitAt(ulong scenePtr, string effectHandle, int count,
            float px, float py, float pz,
            bool hasDirection, float dx, float dy, float dz,
            float vx, float vy, float vz,
            float sizeScale, float speedScale, float lifetimeScale,
            float r, float g, float b, float a);
        // kind: 0 particles, 1 sequences, 2 events
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern long Particles_GetDropCount(ulong scenePtr, int kind);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Particles_ResetDropStats(ulong scenePtr);

        // BillboardTextComponent
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern string BillboardText_GetText(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void BillboardText_SetText(ulong scenePtr, ulong entityId, string value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern string BillboardText_GetFontHandle(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void BillboardText_SetFontHandle(ulong scenePtr, ulong entityId, string handle);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float BillboardText_GetFontSize(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void BillboardText_SetFontSize(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float BillboardText_GetColorR(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float BillboardText_GetColorG(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float BillboardText_GetColorB(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float BillboardText_GetColorA(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void BillboardText_SetColorR(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void BillboardText_SetColorG(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void BillboardText_SetColorB(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void BillboardText_SetColorA(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int BillboardText_GetAlignment(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void BillboardText_SetAlignment(ulong scenePtr, ulong entityId, int value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float BillboardText_GetMinSize(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void BillboardText_SetMinSize(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float BillboardText_GetMaxSize(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void BillboardText_SetMaxSize(ulong scenePtr, ulong entityId, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int BillboardText_GetSortLayer(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void BillboardText_SetSortLayer(ulong scenePtr, ulong entityId, int value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int BillboardText_GetOcclusion(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void BillboardText_SetOcclusion(ulong scenePtr, ulong entityId, int value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float BillboardText_GetOccludedAlpha(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void BillboardText_SetOccludedAlpha(ulong scenePtr, ulong entityId, float value);


        // AudioSourceComponent
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void AudioSource_Play(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void AudioSource_PlayClip(ulong scenePtr, ulong entityId, string clipHandle);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void AudioSource_Stop(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool AudioSource_GetIsPlaying(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float AudioSource_GetVolume(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void AudioSource_SetVolume(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float AudioSource_GetPitch(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void AudioSource_SetPitch(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool AudioSource_GetLoop(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void AudioSource_SetLoop(ulong scenePtr, ulong entityId, bool v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool AudioSource_GetMute(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void AudioSource_SetMute(ulong scenePtr, ulong entityId, bool v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float AudioSource_GetSpatialBlend(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void AudioSource_SetSpatialBlend(ulong scenePtr, ulong entityId, float v);

        // Audio
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern ulong Audio_StartClip(string handle, int bus, float volume, float pitch, float pan, bool loop, float fadeIn);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Audio_PlayAtClip(string handle, float x, float y, float z, int bus, float volume, float minDist, float maxDist, float pitch);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Audio_PreloadClip(string handle);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Audio_StopVoice(ulong voice, float fade);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Audio_IsVoicePlaying(ulong voice);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Audio_GetVoiceVolume(ulong voice);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Audio_SetVoiceVolume(ulong voice, float volume);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Audio_GetVoicePitch(ulong voice);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Audio_SetVoicePitch(ulong voice, float pitch);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Audio_GetVoicePan(ulong voice);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Audio_SetVoicePan(ulong voice, float pan);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Audio_PlayMusicClip(string handle, float volume, float fade);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Audio_StopMusic(float fade);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Audio_SetMusicLevel(float level);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Audio_GetMusicLevel();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Audio_SetMusicCutoff(float hz);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Audio_GetMusicCutoff();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Audio_SetMasterVolume(float volume);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Audio_GetMasterVolume();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Audio_SetSFXVolume(float volume);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Audio_GetSFXVolume();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Audio_SetMusicVolume(float volume);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Audio_GetMusicVolume();

        // LightDirectComponent
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float LightDirect_GetColorR(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float LightDirect_GetColorG(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float LightDirect_GetColorB(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void LightDirect_SetColorR(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void LightDirect_SetColorG(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void LightDirect_SetColorB(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float LightDirect_GetAmbient(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void LightDirect_SetAmbient(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float LightDirect_GetDiffuse(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void LightDirect_SetDiffuse(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float LightDirect_GetSpecular(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void LightDirect_SetSpecular(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float LightDirect_GetDensity(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void LightDirect_SetDensity(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float LightDirect_GetShadowSoftness(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void LightDirect_SetShadowSoftness(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool LightDirect_GetCastShadows(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void LightDirect_SetCastShadows(ulong scenePtr, ulong entityId, bool v);

        // LightPointComponent
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float LightPoint_GetColorR(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float LightPoint_GetColorG(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float LightPoint_GetColorB(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void LightPoint_SetColorR(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void LightPoint_SetColorG(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void LightPoint_SetColorB(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float LightPoint_GetAmbient(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void LightPoint_SetAmbient(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float LightPoint_GetDiffuse(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void LightPoint_SetDiffuse(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float LightPoint_GetSpecular(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void LightPoint_SetSpecular(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float LightPoint_GetDensity(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void LightPoint_SetDensity(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float LightPoint_GetConstant(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void LightPoint_SetConstant(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float LightPoint_GetLinear(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void LightPoint_SetLinear(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float LightPoint_GetExp(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void LightPoint_SetExp(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float LightPoint_GetRange(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void LightPoint_SetRange(ulong scenePtr, ulong entityId, float v);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool LightPoint_GetCastShadows(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void LightPoint_SetCastShadows(ulong scenePtr, ulong entityId, bool v);

        // Entity components
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Entity_AddComponent(ulong scenePtr, ulong entityId, string name);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Entity_RemoveComponent(ulong scenePtr, ulong entityId, string name);

        // Tag component
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern string TagComponent_GetName(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void TagComponent_SetName(ulong scenePtr, ulong entityId, string v);

        // Mouse
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int Input_GetMouseX();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int Input_GetMouseY();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Input_GetMouseButton(int button);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Input_GetMouseButtonDown(int button);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Input_GetMouseButtonUp(int button);

        // Touchscreen
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int Input_GetTouchCount();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Input_GetTouch(int index, out int id, out float x, out float y);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Input_HasTouchscreen();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Input_ShowKeyboard(bool shown);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Screen_GetSafeInsets(out float left, out float top, out float right, out float bottom);

        // Gamepad
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Input_GetGamepadButton(int gamepadIndex, int button);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Input_GetGamepadAxis(int gamepadIndex, int axis);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int Input_GetConnectedGamepadCount();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Input_IsGamepadConnected(int gamepadIndex);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern string Input_GetGamepadName(int gamepadIndex);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Input_Rumble(int gamepadIndex, float low, float high, float seconds);

        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Input_CanVibrate();

        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Input_Vibrate(float low, float high, float seconds);

        // Application
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern string Application_GetGameCommit();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern string Application_GetEngineCommit();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern string Application_GetCompatibility();

        // Discord
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Discord_Show(string details, string state, string largeImage, string largeText,
            string smallImage, string smallText, long since, int players, int most);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Discord_Clear();

        // Developer tools
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool DeveloperTools_GetConsoleAllowed();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void DeveloperTools_SetConsoleAllowed(bool allowed);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool DeveloperTools_GetProfilerAllowed();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void DeveloperTools_SetProfilerAllowed(bool allowed);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Profiler_Begin(string name);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Profiler_End();

        // Entity tags
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Entity_HasTag(ulong scenePtr, ulong entityId, string tag);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Entity_AddTag(ulong scenePtr, ulong entityId, string tag);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Entity_RemoveTag(ulong scenePtr, ulong entityId, string tag);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern Entity[] Scene_FindEntitiesByTag(ulong scenePtr, string tag);

        // Entity validity
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Entity_IsValid(ulong scenePtr, ulong entityId);

        // Child entity access
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int Entity_GetChildCount(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern Entity Entity_GetChild(ulong scenePtr, ulong entityId, int index);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Entity_SetParent(ulong scenePtr, ulong entityId, ulong parentEntityId);

        // UIDocument
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void UIDocument_SetInt(ulong scenePtr, ulong entityId, string name, int value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int UIDocument_GetInt(ulong scenePtr, ulong entityId, string name);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void UIDocument_SetFloat(ulong scenePtr, ulong entityId, string name, float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float UIDocument_GetFloat(ulong scenePtr, ulong entityId, string name);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void UIDocument_SetString(ulong scenePtr, ulong entityId, string name, string value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern string UIDocument_GetString(ulong scenePtr, ulong entityId, string name);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void UIDocument_SetBool(ulong scenePtr, ulong entityId, string name, bool value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool UIDocument_GetBool(ulong scenePtr, ulong entityId, string name);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void UIDocument_SetVisible(ulong scenePtr, ulong entityId, bool visible);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool UIDocument_GetVisible(ulong scenePtr, ulong entityId);

        // Console Manager
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void ConsoleManager_RegisterCommand(
            string name, string description,
            string[] paramNames, int[] paramTypes,
            bool[] paramOptionals, string[] paramDefaults, int flags,
            System.Action<System.IntPtr> callback);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool ConsoleManager_GetCheats();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void ConsoleManager_SetCheats(bool enabled);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool ConsoleManager_GetCheatsUsed();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void ConsoleManager_ResetCheats();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void ConsoleManager_UnregisterCommand(string name);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void ConsoleManager_Execute(string commandLine);

        // CommandContext typed accessors (native pointer, valid only
        // during the callback). Mirrors the C++ side.
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int CommandContext_Int(System.IntPtr ctx, string name);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float CommandContext_Float(System.IntPtr ctx, string name);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool CommandContext_Bool(System.IntPtr ctx, string name);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern string CommandContext_String(System.IntPtr ctx, string name);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void CommandContext_Vec2(System.IntPtr ctx, string name, out float x, out float y);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void CommandContext_Vec3(System.IntPtr ctx, string name, out float x, out float y, out float z);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void CommandContext_Vec4(System.IntPtr ctx, string name, out float x, out float y, out float z, out float w);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool CommandContext_Has(System.IntPtr ctx, string name);

        // Debug Logging
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Debug_Log(string message);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Debug_LogWarning(string message);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Debug_LogError(string message);

        // Settings - Quality
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int Settings_GetShadowQuality();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Settings_SetShadowQuality(int quality);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int Settings_GetAnisotropicFiltering();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Settings_SetAnisotropicFiltering(int value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int Settings_GetTextureQuality();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Settings_SetTextureQuality(int value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int Settings_GetCharacterTextureQuality();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Settings_SetCharacterTextureQuality(int value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Settings_GetRenderScale();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Settings_SetRenderScale(float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Settings_GetLodPixelError();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Settings_SetLodPixelError(float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int Settings_GetFog();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Settings_SetFog(int value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int Settings_GetFrameLimit();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Settings_SetFrameLimit(int value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int Settings_GetWindowMode();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Settings_SetWindowMode(int mode);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Settings_ApplyPreset(int preset);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int Settings_GetRecommendedPreset();

        // Files
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern string Files_ReadText(string virtualPath);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Files_Exists(string virtualPath);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern long Files_GetModifiedTime(string virtualPath);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Files_WriteText(string virtualPath, string text);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern byte[] Files_ReadBytes(string path);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Files_WriteBytes(string path, byte[] bytes);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern string[] Files_List(string folder);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Files_ShowFolder(string folder);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Files_Delete(string virtualPath);

        // TextAsset
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern string TextAsset_ReadText(string asset);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern long TextAsset_GetModifiedTime(string asset);

        // Trails
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern ulong Trails_Begin(ulong scenePtr, string effectHandle, float width, float r, float g, float b, float a);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Trails_Append(ulong scenePtr, ulong trail, float x, float y, float z);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Trails_Stop(ulong scenePtr, ulong trail);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Trails_Clear(ulong scenePtr, ulong trail);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Trails_IsAlive(ulong scenePtr, ulong trail);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int Trails_GetCount(ulong scenePtr);

        // Model nodes. `pose` is 12 floats: position, rotation, forward, up.
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Model_GetNodePose(string modelHandle, string nodeName, int relativeToMesh, float[] pose);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Entity_GetModelNodePose(ulong scenePtr, ulong entityId, string nodeName, float[] pose);

        // Cursor
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Cursor_SetState(string state);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern string Cursor_GetState();

        // Settings - Graphics
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Settings_GetVSync();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Settings_SetVSync(bool value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Settings_GetSSAO();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Settings_SetSSAO(bool value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Settings_GetReflections();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Settings_SetReflections(bool value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Settings_GetParticleLights();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Settings_SetParticleLights(bool value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Settings_GetBloom();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Settings_SetBloom(bool value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Settings_GetMotionBlur();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Settings_SetMotionBlur(bool value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Settings_GetShadows();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Settings_SetShadows(bool value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Settings_GetRTShadows();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Settings_SetRTShadows(bool value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Settings_IsRTSupported();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Settings_IsMobile();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int Settings_GetAAMode();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Settings_SetAAMode(int mode);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Settings_GetBloomIntensity();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Settings_SetBloomIntensity(float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Settings_GetMotionBlurStrength();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Settings_SetMotionBlurStrength(float value);

        // Settings - Audio
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Settings_GetMasterVolume();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Settings_SetMasterVolume(float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Settings_GetMusicVolume();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Settings_SetMusicVolume(float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern float Settings_GetSFXVolume();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Settings_SetSFXVolume(float value);

        // Networking
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Network_StartServer(string ip, int port);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Network_StopServer();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Network_ConnectToServer(string ip, int port);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Network_Disconnect();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Network_IsServer();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Network_IsClient();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Network_IsConnected();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int Network_GetRole();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Network_SetTickRate(int ticksPerSecond);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int Network_GetTickRate();

        // Network RPCs
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Network_SendServerRpc(ulong scenePtr, ulong entityId, string rpcName, object[] args, int channel, bool reliable, bool ordered);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Network_SendClientRpc(ulong scenePtr, ulong entityId, string rpcName, object[] args, int channel, bool reliable, bool ordered);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Network_SetPredictionBlend(float value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Network_SetPredictionSnapDistance(float value);

        // Network Scene Manager
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void NetworkSceneManager_LoadScene(string scene, int mode);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void NetworkSceneManager_LoadSceneWithLoading(string targetScene, string loadingScene);

        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern ulong Network_GetLocalSessionId();

        // Matchmaking
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Matchmaking_Connect(string endpoint, string game, string region, bool relayOnly);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Matchmaking_ConnectProject(string region, bool relayOnly);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Matchmaking_Disconnect();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Matchmaking_IsOnline();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern string Matchmaking_GetPlayer();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int Matchmaking_GetVersion();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Matchmaking_Find(string queue, string[] attributes, string data);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Matchmaking_CancelSearch();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Matchmaking_IsSearching();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Matchmaking_CreateLobby(string[] attributes, string data, int maxPlayers);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Matchmaking_JoinLobby(string code, string data);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Matchmaking_LeaveLobby();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Matchmaking_SetLobby(string[] attributes);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Matchmaking_SetData(string data);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Matchmaking_Kick(string player);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Matchmaking_StartLobby();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern string[] Matchmaking_GetLobby();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern string[] Matchmaking_GetMatch();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Matchmaking_FinishMatch(string[] result);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Matchmaking_LeaveMatch();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Matchmaking_IsConnected(string player);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Matchmaking_Send(string player, byte[] data, bool reliable, bool ordered, int channel);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern bool Matchmaking_Broadcast(byte[] data, bool reliable, bool ordered, int channel);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern byte[] Matchmaking_Receive();
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern string Matchmaking_GetSender();

        // Network Identity Component
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern uint NetworkIdentity_GetNetId(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern int NetworkIdentity_GetAuthority(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern ulong NetworkIdentity_GetOwnerSessionId(ulong scenePtr, ulong entityId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void NetworkIdentity_SetOwnerSessionId(ulong scenePtr, ulong entityId, ulong sessionId);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void NetworkIdentity_SetAuthority(ulong scenePtr, ulong entityId, int authority);

        // Network Synced Variables (used internally by NetworkVariable<T>)
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern void Network_SetSyncVar(ulong scenePtr, ulong entityId, string name, object value);
        [MethodImplAttribute(MethodImplOptions.InternalCall)]
        public static extern object Network_GetSyncVar(ulong scenePtr, ulong entityId, string name);
    }
}