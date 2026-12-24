#version 450
#extension GL_GOOGLE_include_directive : require

layout (location = 0) in vec3 inPosition;
layout (location = 1) in vec3 inColor;
layout (location = 2) in vec2 inUV;
layout (location = 3) in vec3 inNormal;
layout (location = 4) in vec3 inTangent;
layout (location = 5) in vec3 inBiTangent;
layout (location = 6) in ivec4 inBoneIndices;
layout (location = 7) in vec4 inBoneWeights;

layout (push_constant) uniform PushConstants {
    mat4 mvp;
    uint useSkinning;
};

#define BONE_SET 0
#include "skinning.glsl"

void main() {
    vec4 pos = vec4(inPosition, 1.0);

    if (useSkinning != 0) {
        float totalWeight = inBoneWeights.x + inBoneWeights.y
        + inBoneWeights.z + inBoneWeights.w;
        if (totalWeight > 0.0) {
            mat4 skin = skinMatrix(inBoneIndices, inBoneWeights);
            pos = skin * pos;
        }
    }

    gl_Position = mvp * pos;
}
