#version 450
#extension GL_GOOGLE_include_directive : require

#include "noise.glsl"
#include "pixel_size.glsl"
#include "view_direction.glsl"

#define SHADOW_MAP_CASCADE_COUNT 4

layout(set = 0, binding = 0) uniform sampler2D samplerViewPos;
layout(set = 0, binding = 1) uniform sampler2D samplerWorldPos;
layout(set = 0, binding = 2) uniform sampler2D samplerDepth;
layout(set = 0, binding = 3) uniform sampler2D samplerNormal;
layout(set = 0, binding = 4) uniform sampler2D samplerAlbedo;
layout(set = 0, binding = 5) uniform sampler2D samplerMaterial;
layout(set = 1, binding = 0) uniform sampler2D samplerSSAO;

#ifdef USE_RT_SHADOWS
layout(set = 3, binding = 0, r32ui) readonly uniform uimage2D rtShadowMask;
#endif

#define LIGHTS_SET 2
#include "lights.glsl"

layout(set = 2, binding = 1, std140) uniform Camera {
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

layout(set = 2, binding = 2) uniform ShadowMapMatrices {
    mat4 viewProjectionMatrix[SHADOW_MAP_CASCADE_COUNT];
    int enableShadows;
} shadowMatrices;


layout(set = 2, binding = 3) uniform sampler2DArrayShadow shadowMap;

#ifdef USE_IBL
  #ifdef USE_RT_SHADOWS
    layout (set = 4, binding = 0) uniform samplerCube irradianceMap;
layout (set = 4, binding = 1) uniform samplerCube prefilterMap;
layout (set = 4, binding = 2) uniform sampler2D brdfLUT;
#else
    layout (set = 3, binding = 0) uniform samplerCube irradianceMap;
layout (set = 3, binding = 1) uniform samplerCube prefilterMap;
layout (set = 3, binding = 2) uniform sampler2D brdfLUT;
#endif
#endif

layout(location = 0) in vec2 inUV;

layout(location = 0) out vec4 outFragColor;


const mat4 biasMat = mat4(
0.5, 0.0, 0.0, 0.0,
0.0, 0.5, 0.0, 0.0,
0.0, 0.0, 1.0, 0.0,
0.5, 0.5, 0.0, 1.0
);

// 16-sample Poisson disk for shadow filtering
const vec2 poissonDisk[16] = vec2[](
    vec2(-0.94201624, -0.39906216),
    vec2( 0.94558609, -0.76890725),
    vec2(-0.09418410, -0.92938870),
    vec2( 0.34495938,  0.29387760),
    vec2(-0.91588581,  0.45771432),
    vec2(-0.81544232, -0.87912464),
    vec2(-0.38277543,  0.27676845),
    vec2( 0.97484398,  0.75648379),
    vec2( 0.44323325, -0.97511554),
    vec2( 0.53742981, -0.47373420),
    vec2(-0.26496911, -0.41893023),
    vec2( 0.79197514,  0.19090188),
    vec2(-0.24188840,  0.99706507),
    vec2(-0.81409955,  0.91437590),
    vec2( 0.19984126,  0.78641367),
    vec2( 0.14383161, -0.14100790)
);

// How much of the sun arrives, from one cascade. Poisson disk PCF.
float sampleShadowCascade(vec3 worldPos, vec3 normal, vec3 sunDir, uint cascadeIndex, float softness) {
    mat4 toMap = shadowMatrices.viewProjectionMatrix[cascadeIndex];
    ivec2 smSize = textureSize(shadowMap, 0).xy;
    float filterRadius = (1.5 + float(cascadeIndex) * 0.5) * softness;

    // The filter also looks at the ground next to the point, which on a slope
    // is nearer to the sun. Lifting the point by as much as that can be keeps
    // a surface from shading itself.
    float texel = 2.0 / (length(vec3(toMap[0][0], toMap[1][0], toMap[2][0])) * float(smSize.x));
    float cosine = clamp(dot(normal, sunDir), 0.0, 1.0);
    float slope = sqrt(1.0 - cosine * cosine);
    vec3 lifted = worldPos + normal * ((filterRadius + 1.0) * texel * slope + 0.001);

    vec4 shadowCoord = biasMat * toMap * vec4(lifted, 1.0);
    shadowCoord /= shadowCoord.w;

    if (shadowCoord.z < 0.0 || shadowCoord.z > 1.0 ||
        shadowCoord.x < 0.0 || shadowCoord.x > 1.0 ||
        shadowCoord.y < 0.0 || shadowCoord.y > 1.0) {
        return 1.0;
    }

    vec2 screenPos = gl_FragCoord.xy;
    float angle = interleavedGradientNoise(screenPos) * 6.283185;
    float s = sin(angle);
    float c = cos(angle);
    mat2 rotation = mat2(c, s, -s, c);

    vec2 texelSize = 1.0 / vec2(smSize);

    float shadow = 0.0;
    for (int i = 0; i < 16; ++i) {
        vec2 offset = rotation * poissonDisk[i] * filterRadius * texelSize;
        vec2 sampleUV = shadowCoord.xy + offset;
        shadow += texture(shadowMap, vec4(sampleUV, float(cascadeIndex), shadowCoord.z));
    }
    return shadow / 16.0;
}

#ifndef USE_RT_SHADOWS
const float CONTACT_LENGTH = 0.3;
// What is on the screen has no back, so how thick it is has to be guessed:
// this many pixels. Up close that is thin, or a strand of hair well in front
// of a face would darken it. From far away it keeps the shadows of small things.
const float CONTACT_THICKNESS_PIXELS = 8.0;
const float CONTACT_MIN_THICKNESS = 0.02;
const float CONTACT_MAX_THICKNESS = 0.15;
// Enough that no step is longer than the thinnest thing.
const float CONTACT_MIN_STEPS = 15.0;
const float CONTACT_MAX_STEPS = 64.0;
const float CONTACT_STEPS_PER_PIXEL = 0.4;

// Where a point of the view is on the screen.
vec2 onScreen(vec3 p) {
    vec4 clip = cam.projection * vec4(p, 1.0);
    return clip.xy / clip.w * 0.5 + 0.5;
}

// Whether what is on the screen at uv lies in front of a point, by no less
// than reach.x and no more than reach.y.
bool contactBlocked(vec3 p, vec2 uv, vec2 reach) {
    float behind = p.z - texture(samplerDepth, uv).r;
    return behind > reach.x && behind < reach.y;
}

// Short shadows for lights without a shadow map and for what is too fine for
// the cascades. Follows the way to the light through what is on the screen.
// Returns how much light arrives.
float contactShadow(vec3 viewPos, vec3 normal, vec3 toLight, float dist) {
    vec2 size = vec2(textureSize(samplerDepth, 0));
    float pixel = pixelSize(cam.projection, viewPos.z, size.y);
    float bias = pixel + 0.004;
    vec2 reach = vec2(bias, bias + clamp(pixel * CONTACT_THICKNESS_PIXELS, CONTACT_MIN_THICKNESS, CONTACT_MAX_THICKNESS));
    vec3 start = viewPos + mat3(cam.viewMatrix) * normal * pixel * 1.5;
    vec3 way = mat3(cam.viewMatrix) * toLight * min(CONTACT_LENGTH, dist);
    float across = length((onScreen(start + way) - onScreen(start)) * size);
    int steps = int(clamp(across * CONTACT_STEPS_PER_PIXEL, CONTACT_MIN_STEPS, CONTACT_MAX_STEPS));
    float jitter = interleavedGradientNoise(gl_FragCoord.xy);
    float free = 0.0;
    for (int i = 0; i < steps; ++i) {
        float t = (float(i) + jitter) / float(steps);
        vec3 p = start + way * t;
        vec2 uv = onScreen(p);
        if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) {
            break;
        }
        if (contactBlocked(p, uv, reach)) {
            // How dark it is depends on where the shadow begins, not on where
            // a step happened to land.
            for (int k = 0; k < 3; ++k) {
                float middle = 0.5 * (free + t);
                p = start + way * middle;
                if (contactBlocked(p, onScreen(p), reach)) {
                    t = middle;
                } else {
                    free = middle;
                }
            }
            return smoothstep(0.4, 1.0, t);
        }
        free = t;
    }
    return 1.0;
}
#endif

#include "ambient.glsl"

void main() {
    vec4 viewData = texture(samplerViewPos, inUV);
    vec3 viewPos = viewData.rgb;
    float linearDepth = viewData.w;

    vec3 worldPos = texture(samplerWorldPos, inUV).rgb;
    vec3 normal = normalize(texture(samplerNormal, inUV).rgb * 2.0 - 1.0);
    vec4 albedo = texture(samplerAlbedo, inUV);
    if (albedo.a < 0.5) {
        discard;
    }
    vec4 material = texture(samplerMaterial, inUV); // specular, roughness, metallic, emissive
    float matSpecular = material.r;
    float matRoughness = material.g;
    float matMetallic = material.b;
    float matEmissive = material.a;

    float ambientOcclusion;
    if (cam.enableSSAO != 0) {
        ambientOcclusion = texture(samplerSSAO, inUV).r;
    } else {
        ambientOcclusion = 1.0f;
    }
    // Some of it dims direct light too, or a strong lamp would wash it out.
    float directOcclusion = mix(1.0, ambientOcclusion, 0.5);
    vec3 viewDir = viewDirection(cam.viewMatrix, cam.projection, cam.position, worldPos);
    LitSurface target = litSurface(normal, viewDir, albedo.rgb, matSpecular, matRoughness, matMetallic);
    vec3 diffuseColor = target.diffuse;

    // Debug views (early out before lighting)
    // 3=normals, 4=world pos, 5=raw G-buffer normal, 6=albedo, 7=depth
    // 8=vertex normals only (no normal map, set in geometry shader)
    if (cam.debugCascades >= 3 && cam.debugCascades <= 8) {
        if (cam.debugCascades == 3 || cam.debugCascades == 8) {
            outFragColor = vec4(normal * 0.5 + 0.5, 1.0);
        } else if (cam.debugCascades == 4) {
            outFragColor = vec4(fract(worldPos * 0.1), 1.0);
        } else if (cam.debugCascades == 5) {
            outFragColor = vec4(texture(samplerNormal, inUV).rgb, 1.0);
        } else if (cam.debugCascades == 6) {
            outFragColor = albedo;
        } else if (cam.debugCascades == 7) {
            float d = texture(samplerDepth, inUV).r;
            float v = d / cam.far;
            outFragColor = vec4(v, v, v, 1.0);
        }
        return;
    }

#ifdef USE_RT_SHADOWS
    // RT shadows: per-light shadow bitmask in r32ui image.
    // Bit i = 1 means light i is visible (lit), 0 means shadowed.
    // Order matches the RT shadow UBO: directional lights first, then point lights.
    uint rtMask = imageLoad(rtShadowMask, ivec2(gl_FragCoord.xy)).r;
    int rtLightIndex = 0;

    // Directional lights with per-light RT shadow
    vec3 dirResult = vec3(0.0);
    for (int i = 0; i < lights.directLightCount; i++) {
        LightDirect light = lights.directLights[i];
        vec3 lDir = -normalize(light.direction);
        vec3 ambient = light.base.ambient * diffuseColor * ambientOcclusion * light.base.color * light.base.density;
        vec3 lit = reflectLight(target, light.base, lDir) * light.base.color * light.base.density;

        float shadow = float((rtMask >> rtLightIndex) & 1u);
        rtLightIndex++;

        dirResult += ambient + lit * shadow;
    }

    // Point lights with per-light RT shadow
    vec3 pointResult = vec3(0.0);
    PointList near = pointLightsAt(inUV, viewPos.z);
    for (uint n = 0; n < near.count; n++) {
        uint i = pointLightIndex(near, n);
        LightPoint light = pointLights[i];
        vec3 toLight = light.base.position - worldPos;
        float dist = max(length(toLight), 1e-4);
        toLight /= dist;
        float atten = pointAttenuation(light, dist);
        float pAmbient = light.base.ambient * atten;
        vec3 ambient = pAmbient * diffuseColor * ambientOcclusion;
        vec3 lit = reflectLight(target, light.base, toLight) * atten;
        // Only the first of a long list are traced.
        uint bit = uint(lights.directLightCount) + i;
        float shadow = bit < 32 && light.castShadows != 0 ? float((rtMask >> bit) & 1u) : 1.0;

        pointResult += (ambient + lit * shadow) * light.base.color * light.base.density;
    }

    vec3 sceneAmbient = ambientLight(normal, viewDir, diffuseColor, target.mirrored, matRoughness, matMetallic) * ambientOcclusion;

    vec3 finalColor = clamp(dirResult + pointResult + sceneAmbient
        + albedo.rgb * matEmissive, 0.0, 1.0);

    if (cam.debugCascades == 2) {
        finalColor = vec3(matRoughness, matMetallic, matSpecular);
    }

    outFragColor = vec4(finalColor, albedo.a);
#else
    // Cascaded shadow map path. The renderer puts the directional lights
    // that cast shadows first. The first of them is the sun and gets the
    // cascades; every other light adds to the scene without shadows.
    // TOCHECK: not run on a GPU. Check a second directional light adds to
    // the scene, that the sun's shadow softness widens its shadow edges, and
    // that a light with shadows off never takes over the cascades.
    vec3 sunAmbientContrib = vec3(0.0);
    vec3 sunDiffSpecContrib = vec3(0.0);
    vec3 fillResult = vec3(0.0);
    vec3 sunDir = vec3(0.0);
    float sunSoftness = 1.0;
    bool hasSun = false;
    for (int i = 0; i < lights.directLightCount; i++) {
        LightDirect light = lights.directLights[i];
        vec3 lDir = -normalize(light.direction);
        vec3 ambientContrib = light.base.ambient * diffuseColor * ambientOcclusion * light.base.color * light.base.density;
        vec3 diffSpecContrib = reflectLight(target, light.base, lDir) * light.base.color * light.base.density;
        if (i == 0 && light.castShadows != 0) {
            hasSun = true;
            sunDir = lDir;
            sunSoftness = light.shadowSoftness;
            sunAmbientContrib = ambientContrib;
            sunDiffSpecContrib = diffSpecContrib;
        } else {
            fillResult += ambientContrib + diffSpecContrib;
        }
    }

    vec3 pointResult = vec3(0.0);
    PointList near = pointLightsAt(inUV, viewPos.z);
    for (uint n = 0; n < near.count; n++) {
        uint i = pointLightIndex(near, n);
        LightPoint light = pointLights[i];
        vec3 toLight = light.base.position - worldPos;
        float dist = max(length(toLight), 1e-4);
        toLight /= dist;
        float atten = pointAttenuation(light, dist);
        float pAmbient = light.base.ambient * atten;
        vec3 ambient = pAmbient * diffuseColor * ambientOcclusion;
        vec3 lit = reflectLight(target, light.base, toLight) * atten;
        if (shadowMatrices.enableShadows != 0 && light.castShadows != 0 && dot(normal, toLight) * atten * light.base.density > 0.02) {
            lit *= contactShadow(viewPos, normal, toLight, dist);
        }
        lit *= directOcclusion;
        pointResult += (ambient + lit) * light.base.color * light.base.density;
    }

    float shadow = 1.0;
    uint cascadeIndex = 0;
    if (shadowMatrices.enableShadows != 0 && hasSun) {
        for(uint i = 0; i < SHADOW_MAP_CASCADE_COUNT - 1; ++i) {
            if (viewPos.z > cam.cascadeSplits[i]) {
                cascadeIndex = i + 1;
            }
        }

        shadow = sampleShadowCascade(worldPos, normal, sunDir, cascadeIndex, sunSoftness);

        if (cascadeIndex < SHADOW_MAP_CASCADE_COUNT - 1) {
            float splitDepth = cam.cascadeSplits[cascadeIndex];
            float prevSplit = (cascadeIndex == 0) ? 0.0 : cam.cascadeSplits[cascadeIndex - 1];
            float cascadeRange = splitDepth - prevSplit;
            float blendZone = cascadeRange * 0.15;
            float distToEdge = viewPos.z - splitDepth;

            if (distToEdge > -blendZone && distToEdge < 0.0) {
                float blendFactor = smoothstep(0.0, 1.0, (distToEdge + blendZone) / blendZone);
                float nextShadow = sampleShadowCascade(worldPos, normal, sunDir, cascadeIndex + 1, sunSoftness);
                shadow = mix(shadow, nextShadow, blendFactor);
            }
        }
    }

    if (shadowMatrices.enableShadows != 0 && hasSun && shadow > 0.0 && dot(normal, sunDir) > 0.0) {
        shadow *= contactShadow(viewPos, normal, sunDir, CONTACT_LENGTH);
    }
    shadow *= directOcclusion;

    vec3 sceneAmbient = ambientLight(normal, viewDir, diffuseColor, target.mirrored, matRoughness, matMetallic) * ambientOcclusion;

    vec3 finalColor = clamp(sunAmbientContrib + sunDiffSpecContrib * shadow + fillResult + pointResult + sceneAmbient
        + albedo.rgb * matEmissive, 0.0, 1.0);

    if (cam.debugCascades == 1) {
        const vec3 cascadeColors[4] = vec3[](
            vec3(1.0, 0.2, 0.2),  // red = cascade 0 (nearest)
            vec3(0.2, 1.0, 0.2),  // green = cascade 1
            vec3(0.2, 0.2, 1.0),  // blue = cascade 2
            vec3(1.0, 1.0, 0.2)   // yellow = cascade 3 (farthest)
        );
        finalColor = mix(finalColor, cascadeColors[cascadeIndex], 0.35);
    } else if (cam.debugCascades == 2) {
        // Debug material G-buffer: R=roughness G=metallic B=specular
        finalColor = vec3(matRoughness, matMetallic, matSpecular);
    }

    outFragColor = vec4(finalColor, albedo.a);
#endif
}