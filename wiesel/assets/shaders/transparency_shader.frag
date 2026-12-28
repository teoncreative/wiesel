#version 450
#extension GL_GOOGLE_include_directive : require

#ifdef USE_IBL
layout (set = 3, binding = 0) uniform samplerCube irradianceMap;
layout (set = 3, binding = 1) uniform samplerCube prefilterMap;
layout (set = 3, binding = 2) uniform sampler2D brdfLUT;
#endif

layout(set = 0, binding = 1) uniform sampler2D baseTexture; // diffuse
layout(set = 0, binding = 2) uniform sampler2D normalMap;
layout(set = 0, binding = 3) uniform sampler2D specularMap;
layout(set = 0, binding = 4) uniform sampler2D heightMap;
layout(set = 0, binding = 5) uniform sampler2D albedoMap;
layout(set = 0, binding = 6) uniform sampler2D roughnessMap;
layout(set = 0, binding = 7) uniform sampler2D metallicMap;
layout (set = 0, binding = 8) uniform sampler2D opacityMap;

// Set 1: global data (lights + camera)
#define LIGHTS_SET 1
#include "lights.glsl"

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
    float time;
} cam;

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

layout(location = 0) out vec4 outFragColor;
#ifdef USE_GLOW_TARGET
// What the surface sends to bloom in its selective mode. It carries the same
// coverage as the color, so a surface that does not glow hides the glow of
// the ones behind it.
layout(location = 1) out vec4 outGlow;
#endif

#include "mesh_surface.glsl"
//@surface

void main() {
    Surface s = baseSurface();
#ifdef WIESEL_SURFACE
    surface(s, surfaceInput());
#endif
    if (s.alpha < 0.01) {
        discard;
    }

    float matSpecular = s.specular;
    float matRoughness = s.roughness;
    float matMetallic = s.metallic;
    vec3 normal = s.normal;
    vec3 albedo = s.albedo;
    vec3 viewDir = viewDirection(cam.viewMatrix, cam.projection, cam.position, inWorldPos);

    LitSurface target = litSurface(normal, viewDir, albedo, matSpecular, matRoughness, matMetallic);
    vec3 diffuseColor = target.diffuse;

    // Inline forward lighting (no shadows, no SSAO)
    vec3 result = vec3(0.0);

    // Directional lights
    for (int i = 0; i < lights.directLightCount; i++) {
        LightDirect light = lights.directLights[i];
        vec3 lDir = -normalize(light.direction);
        vec3 ambient = light.base.ambient * diffuseColor * light.base.color * light.base.density;
        vec3 lit = reflectLight(target, light.base, lDir) * light.base.color * light.base.density;
        result += ambient + lit;
    }

    // Point lights
    vec4 clip = cam.projection * cam.viewMatrix * vec4(inWorldPos, 1.0);
    float depth = (cam.viewMatrix * vec4(inWorldPos, 1.0)).z;
    PointList near = pointLightsAt(clip.xy / clip.w * 0.5 + 0.5, depth);
    for (uint n = 0; n < near.count; n++) {
        LightPoint light = pointLights[pointLightIndex(near, n)];
        vec3 toLight = light.base.position - inWorldPos;
        float dist = max(length(toLight), 1e-4);
        toLight /= dist;
        float atten = pointAttenuation(light, dist);
        float pAmbient = light.base.ambient * atten;
        vec3 ambient = pAmbient * diffuseColor;
        vec3 lit = reflectLight(target, light.base, toLight) * atten;
        result += (ambient + lit) * light.base.color * light.base.density;
    }

    // Scene ambient
    #ifdef USE_IBL
    // Diffuse irradiance only - no specular IBL for transparent surfaces.
    // Specular environment reflections require per-room probes or SSR to
    // look correct indoors; the global skybox cubemap produces artifacts.
    vec3 irradiance = texture(irradianceMap, normal).rgb;
    vec3 sceneAmbient = diffuseColor * (1.0 - matMetallic) * irradiance * cam.ambient.w;
    #else
    vec3 sceneAmbient = diffuseColor * (1.0 - matMetallic) * cam.ambient.rgb * cam.ambient.w;
    #endif

    // Premultiplied alpha: composite blend is src*1 + dst*(1-srcAlpha),
    // so RGB must be pre-multiplied by alpha. Pixels with alpha=0 on the
    // cleared (0,0,0,0) background contribute nothing.
    vec3 finalColor =
        clamp(result + sceneAmbient + albedo * s.emissive, 0.0, 1.0);
    outFragColor = vec4(finalColor * s.alpha, s.alpha);
#ifdef USE_GLOW_TARGET
    outGlow = vec4(finalColor * s.alpha * clamp(s.glow, 0.0, 1.0), s.alpha);
#endif
}