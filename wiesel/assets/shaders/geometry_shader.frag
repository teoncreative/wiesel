#version 450
#extension GL_GOOGLE_include_directive : require

struct LightBase {
    vec3 position;
    float _pad0;
    vec3 color;
    float _pad1;
    float ambient;
    float diffuse;
    float specular;
    float density;
};

struct LightDirect {
    vec3 direction;
    float _pad;
    float shadowSoftness;
    int castShadows;
    LightBase base;
};

struct LightPoint {
    LightBase base;

    float constant;
    float linear;
    float exp;
};

layout (set = 1, binding = 1, std140) uniform Camera {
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
    float time;
} cam;

layout(set = 0, binding = 1) uniform sampler2D baseTexture; // diffuse
layout(set = 0, binding = 2) uniform sampler2D normalMap;
layout(set = 0, binding = 3) uniform sampler2D specularMap;
layout(set = 0, binding = 4) uniform sampler2D heightMap;
layout(set = 0, binding = 5) uniform sampler2D albedoMap;
layout(set = 0, binding = 6) uniform sampler2D roughnessMap;
layout(set = 0, binding = 7) uniform sampler2D metallicMap;
layout (set = 0, binding = 8) uniform sampler2D opacityMap;

layout(location = 0) in vec3 inWorldPos;
layout(location = 1) in vec3 inColor;
layout(location = 2) in vec2 inUV;
layout(location = 3) in vec3 inNormal;
layout(location = 4) in vec3 inTangent;
layout(location = 5) in vec3 inBiTangent;
layout(location = 6) in flat uint inFlags;
layout(location = 7) in vec3 inViewDir;
layout(location = 8) in vec3 inViewPos;
layout(location = 9) in mat3 inTBN;
layout (location = 12) in flat uint inEntityId;
layout (location = 13) in flat vec4 inColorTint;
layout (location = 14) in flat vec4 inMaterialParams;
layout (location = 15) in flat vec4 inShaderParams;

layout(location = 0) out vec4 outViewPos;
layout(location = 1) out vec4 outWorldPos;
layout(location = 2) out float outDepth;
layout(location = 3) out vec4 outNormal;
layout(location = 4) out vec4 outAlbedo;
layout(location = 5) out vec4 outMaterial;
layout (location = 6) out uint outEntityId;


#include "mesh_surface.glsl"
//@surface

void main() {
    Surface s = baseSurface();
#ifdef WIESEL_SURFACE
    surface(s, surfaceInput());
#endif
    if (s.alpha < 0.5) {
        discard;
    }

    vec3 normal = s.normal;
    // Debug: force vertex normal only (skip normal map)
    if (cam.debugCascades == 8) {
        normal = normalize(inNormal);
    }

    outViewPos = vec4(inViewPos, 1.0);
    // View depth, the same for perspective and orthographic cameras.
    outDepth = inViewPos.z;
    outWorldPos = vec4(inWorldPos, 1.0);
    // a: how much of this surface glows, read by the selective bloom.
    outNormal = vec4(normal * 0.5 + 0.5, clamp(s.glow, 0.0, 1.0));
    // What is not cut out is solid. Compressed textures come back with a little
    // less, and lighting would let the sky shine through dark surfaces.
    outAlbedo = vec4(s.albedo, 1.0);
    // a: emissive strength, added by the lighting pass as albedo * emissive
    outMaterial = vec4(s.specular, s.roughness, s.metallic, s.emissive);
    outEntityId = inEntityId;
    /*switch(cascadeIndex) {
        case 0 :
            outColor.rgb *= vec3(1.0f, 0.25f, 0.25f);
            break;
        case 1 :
            outColor.rgb *= vec3(0.25f, 1.0f, 0.25f);
            break;
        case 2 :
            outColor.rgb *= vec3(0.25f, 0.25f, 1.0f);
            break;
        case 3 :
            outColor.rgb *= vec3(1.0f, 1.0f, 0.25f);
            break;
    }*/
}