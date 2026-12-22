#version 450
#extension GL_GOOGLE_include_directive : require

#include "view_direction.glsl"

#define MAX_BONES 256

struct InstanceData {
    mat4 modelMatrix;
    mat3 normalMatrix;
    uint entityId;
    uint materialFlags;
    vec4 colorTint;
    vec4 materialParams;
    vec4 shaderParams;
};

layout(set = 0, binding = 0, std140) readonly buffer Instances {
    InstanceData instances[];
};

layout(set = 1, binding = 1, std140) uniform Camera {
    mat4 viewMatrix;
    mat4 projection;
    mat4 invProjection;
    vec3 position;
    float _pad0;
    float near;
    float far;
    vec4 cascadeSplits;
    int enableSSAO;
    int debugCascades;
    mat4 prevViewProjection;
    vec2 taaJitterOffset;
    vec4 ambient; // xyz=color, w=intensity
} cam;

layout(set = 2, binding = 0, std140) uniform BoneMatrices {
    mat4 bones[MAX_BONES];
} boneData;

layout(location = 0) in vec3 inVertexPosition;
layout(location = 1) in vec3 inColor;
layout(location = 2) in vec2 inUV;
layout(location = 3) in vec3 inVertexNormal;
layout(location = 4) in vec3 inTangent;
layout(location = 5) in vec3 inBiTangent;
layout(location = 6) in ivec4 inBoneIndices;
layout(location = 7) in vec4 inBoneWeights;

layout(location = 0) out vec3 outWorldPos;
layout(location = 1) out vec3 outColor;
layout(location = 2) out vec2 outUV;
layout(location = 3) out vec3 outNormal;
layout(location = 4) out vec3 outTangent;
layout(location = 5) out vec3 outBiTangent;
layout(location = 6) out uint outFlags;
layout(location = 7) out vec3 outViewDir;
layout(location = 8) out vec3 outViewPos; // view-space pos
layout(location = 9) out mat3 outTBN;
layout (location = 12) out flat uint outEntityId;
layout (location = 13) out flat vec4 outColorTint;
layout (location = 14) out flat vec4 outMaterialParams;
layout (location = 15) out flat vec4 outShaderParams;

// A mesh without tangents has zero vectors there, which must stay zero.
vec3 safeNormalize(vec3 v) {
    float len = length(v);
    return len > 1e-8 ? v / len : vec3(0.0);
}

void main() {
    InstanceData inst = instances[gl_InstanceIndex];
    mat4 modelMatrix = inst.modelMatrix;

    vec4 localPos = vec4(inVertexPosition, 1.0);
    vec3 localNormal = inVertexNormal;
    vec3 localTangent = inTangent;
    vec3 localBiTangent = inBiTangent;

    // Skeletal animation skinning
    float totalWeight = inBoneWeights.x + inBoneWeights.y
                      + inBoneWeights.z + inBoneWeights.w;
    if (totalWeight > 0.0) {
        mat4 skin = inBoneWeights.x * boneData.bones[inBoneIndices.x]
                  + inBoneWeights.y * boneData.bones[inBoneIndices.y]
                  + inBoneWeights.z * boneData.bones[inBoneIndices.z]
                  + inBoneWeights.w * boneData.bones[inBoneIndices.w];
        localPos = skin * localPos;
        mat3 skin3 = mat3(skin);
        localNormal = skin3 * localNormal;
        localTangent = skin3 * localTangent;
        localBiTangent = skin3 * localBiTangent;
    }

    // world-space
    vec4 worldPos4   = modelMatrix * localPos;
    outWorldPos      = worldPos4.xyz;

    // view-space
    vec4 viewPos4   = cam.viewMatrix * worldPos4;
    outViewPos      = viewPos4.xyz;

    // Normals go by the inverse transpose of the model matrix, which keeps
    // them perpendicular to a surface scaled differently per axis. Tangents
    // lie in the surface and follow the matrix itself; they are then squared
    // up against the normal. The bitangent keeps the side it came out on, so
    // a mirrored mesh keeps its handedness.
    // TOCHECK: not run on a GPU. A plane scaled along one axis under a
    // turned parent should light like the same shape with the scale baked in.
    vec3 worldNormal = safeNormalize(inst.normalMatrix * localNormal);
    vec3 worldTangent = mat3(modelMatrix) * localTangent;
    worldTangent = safeNormalize(worldTangent - worldNormal * dot(worldNormal, worldTangent));
    vec3 worldBiTangent = mat3(modelMatrix) * localBiTangent;
    worldBiTangent = safeNormalize(worldBiTangent
        - worldNormal * dot(worldNormal, worldBiTangent)
        - worldTangent * dot(worldTangent, worldBiTangent));
    outNormal       = worldNormal;
    outTangent      = worldTangent;
    outBiTangent    = worldBiTangent;
    outTBN          = mat3(outTangent, outBiTangent, outNormal);
    outColor = inColor;
    outUV = inUV;
    outFlags = inst.materialFlags;
    outViewDir = viewDirection(cam.viewMatrix, cam.projection, cam.position, outWorldPos);
    outEntityId = inst.entityId;
    outColorTint = inst.colorTint;
    outMaterialParams = inst.materialParams;
    outShaderParams = inst.shaderParams;

    gl_Position    = cam.projection * viewPos4;
}
