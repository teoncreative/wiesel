//
//   Copyright 2026 Metehan Gezer
//
//    Licensed under the Apache License, Version 2.0 (the "License");
//    you may not use this file except in compliance with the License.
//    You may obtain a copy of the License at
//
//        http://www.apache.org/licenses/LICENSE-2.0
//

#pragma once

//
// glm <-> Jolt conversions, shared by the physics translation units.
//
// Lives under src rather than include on purpose: it names Jolt types, and
// nothing outside physics should have to see them. Each file that needed
// these used to carry its own static copy.
//
// Note the quaternion component order. glm stores w first and Jolt takes it
// last, so a straight memberwise copy is wrong in a way that produces a
// plausible-looking rotation rather than an obvious failure.
//

#include <Jolt/Jolt.h>

#include <Jolt/Math/Quat.h>
#include <Jolt/Math/Real.h>
#include <Jolt/Math/Vec3.h>

#include "w_pch.h"

namespace wiesel {

inline JPH::Vec3 ToJolt(const glm::vec3& v) {
  return JPH::Vec3(v.x, v.y, v.z);
}

inline glm::vec3 ToGlm(JPH::Vec3 v) {
  return glm::vec3(v.GetX(), v.GetY(), v.GetZ());
}

inline JPH::Quat ToJoltQuat(const glm::quat& q) {
  return JPH::Quat(q.x, q.y, q.z, q.w);
}

inline glm::quat ToGlmQuat(JPH::Quat q) {
  return glm::quat(q.GetW(), q.GetX(), q.GetY(), q.GetZ());
}

// Jolt uses RVec3 for world positions. In a large-world build that is a
// distinct double-precision type and needs its own conversion; otherwise it
// is an alias for Vec3 and the overloads above already cover it, so defining
// these unconditionally is a redefinition rather than an overload.
#ifdef JPH_DOUBLE_PRECISION
inline glm::vec3 ToGlm(JPH::RVec3 v) {
  return glm::vec3(static_cast<float>(v.GetX()), static_cast<float>(v.GetY()),
                   static_cast<float>(v.GetZ()));
}

inline JPH::RVec3 ToJoltR(const glm::vec3& v) {
  return JPH::RVec3(v.x, v.y, v.z);
}
#else
inline JPH::RVec3 ToJoltR(const glm::vec3& v) {
  return JPH::RVec3(v.x, v.y, v.z);
}
#endif

}  // namespace wiesel
