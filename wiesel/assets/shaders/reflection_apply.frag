#version 450
#extension GL_GOOGLE_include_directive : require

#include "view_direction.glsl"

// What the lit scene gains by mirroring what is on the screen instead of the
// sky. Added to it as a layer without coverage.

layout(set = 0, binding = 0) uniform sampler2D samplerViewPos;
layout(set = 0, binding = 1) uniform sampler2D samplerWorldPos;
layout(set = 0, binding = 2) uniform sampler2D samplerDepth;
layout(set = 0, binding = 3) uniform sampler2D samplerNormal;
layout(set = 0, binding = 4) uniform sampler2D samplerAlbedo;
layout(set = 0, binding = 5) uniform sampler2D samplerMaterial;
layout(set = 1, binding = 0) uniform sampler2D samplerSSAO;
layout(set = 2, binding = 0) uniform sampler2D mirroredImage;

layout(set = 3, binding = 1, std140) uniform Camera {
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

#ifdef USE_IBL
layout(set = 4, binding = 0) uniform samplerCube irradianceMap;
layout(set = 4, binding = 1) uniform samplerCube prefilterMap;
layout(set = 4, binding = 2) uniform sampler2D brdfLUT;
#endif

#include "ambient.glsl"
#include "reflection_params.glsl"

layout(location = 0) in vec2 inUV;
layout(location = 0) out vec4 outColor;

void main() {
    outColor = vec4(0.0);
    vec4 mirrored = textureLod(mirroredImage, inUV, 0.0);
    vec4 albedo = texture(samplerAlbedo, inUV);
    if (albedo.a < 0.5 || mirrored.a <= 0.0) {
        return;
    }
    vec4 material = texture(samplerMaterial, inUV); // specular, roughness, metallic, emissive
    vec3 normal = normalize(texture(samplerNormal, inUV).rgb * 2.0 - 1.0);
    vec3 viewDir = viewDirection(cam.viewMatrix, cam.projection, cam.position, texture(samplerWorldPos, inUV).rgb);
    vec3 F0 = mix(vec3(0.04 * material.r), albedo.rgb, material.b);
    vec3 reflectance = ambientReflectance(F0, material.g, max(dot(normal, viewDir), 0.0));
    float smoothness = 1.0 - smoothstep(params.maxRoughness * 0.6, params.maxRoughness, material.g);
    float open = cam.enableSSAO != 0 ? texture(samplerSSAO, inUV).r : 1.0;
    vec3 sky = mirroredAmbient(normal, viewDir, material.g);
    outColor.rgb = reflectance * (mirrored.rgb * params.strength - sky * mirrored.a) * smoothness * open;
}
