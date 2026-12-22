#version 450

// todo: pass via specialization constant
#define SHADOW_MAP_CASCADE_COUNT 4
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

layout(set = 1, binding = 0, std140) uniform ShadowMapMatrices {
    mat4 viewProjectionMatrix[SHADOW_MAP_CASCADE_COUNT];
    int enableShadows;
} shadowMatrices;

layout(set = 2, binding = 0, std140) uniform BoneMatrices {
    mat4 bones[MAX_BONES];
} boneData;

layout(push_constant) uniform Push {
    int cascadeIndex;
};

layout(location = 0) in vec3 inVertexPosition;
layout(location = 1) in vec3 inColor;
layout(location = 2) in vec2 inUV;
layout(location = 3) in vec3 inVertexNormal;
layout(location = 4) in vec3 inTangent;
layout(location = 5) in vec3 inBiTangent;
layout(location = 6) in ivec4 inBoneIndices;
layout(location = 7) in vec4 inBoneWeights;

layout(location = 0) out vec2 outUV;
layout(location = 1) out uint outFlags;

void main() {
	outUV = inUV;
	outFlags = instances[gl_InstanceIndex].materialFlags;

    mat4 modelMatrix = instances[gl_InstanceIndex].modelMatrix;
    vec4 localPos = vec4(inVertexPosition, 1.0);

    // Skeletal animation skinning
    float totalWeight = inBoneWeights.x + inBoneWeights.y
                      + inBoneWeights.z + inBoneWeights.w;
    if (totalWeight > 0.0) {
        mat4 skin = inBoneWeights.x * boneData.bones[inBoneIndices.x]
                  + inBoneWeights.y * boneData.bones[inBoneIndices.y]
                  + inBoneWeights.z * boneData.bones[inBoneIndices.z]
                  + inBoneWeights.w * boneData.bones[inBoneIndices.w];
        localPos = skin * localPos;
    }

    vec4 worldPos4 = modelMatrix * localPos;
    gl_Position = shadowMatrices.viewProjectionMatrix[cascadeIndex] * worldPos4;
}
