#version 450
#extension GL_GOOGLE_include_directive : require

#include "pixel_size.glsl"

// Blurs what is mirrored: the rougher the surface and the farther away the
// thing, the more. Stays on surfaces that lie in one plane.

layout(set = 0, binding = 0) uniform sampler2D samplerViewPos;
layout(set = 0, binding = 1) uniform sampler2D samplerWorldPos;
layout(set = 0, binding = 2) uniform sampler2D samplerDepth;
layout(set = 0, binding = 3) uniform sampler2D samplerNormal;
layout(set = 0, binding = 4) uniform sampler2D samplerAlbedo;
layout(set = 0, binding = 5) uniform sampler2D samplerMaterial;

layout(set = 1, binding = 0) uniform sampler2D mirroredImage;
layout(set = 1, binding = 1) uniform sampler2D wayImage;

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

layout(location = 0) in vec2 inUV;
layout(location = 0) out vec4 outMirrored;

#ifdef BLUR_VERTICAL
const vec2 AXIS = vec2(0.0, 1.0);
#else
const vec2 AXIS = vec2(1.0, 0.0);
#endif
const float MAX_RADIUS = 28.0;

// How far away the things mirrored around here are. A pixel that mirrors
// nothing takes part in the blur of its neighbors.
float wayAround() {
    vec2 texel = 1.0 / vec2(textureSize(wayImage, 0));
    float sum = 0.0;
    float count = 0.0;
    for (int y = -2; y <= 2; y++) {
        for (int x = -2; x <= 2; x++) {
            float way = textureLod(wayImage, inUV + vec2(x, y) * texel * 4.0, 0.0).r;
            sum += way;
            count += step(1e-4, way);
        }
    }
    return sum / max(count, 1.0);
}

void main() {
    outMirrored = textureLod(mirroredImage, inUV, 0.0);
    vec4 viewData = textureLod(samplerViewPos, inUV, 0.0);
    float way = wayAround();
    if (viewData.a < 0.5 || way <= 0.0) {
        return;
    }
    float roughness = textureLod(samplerMaterial, inUV, 0.0).g;
    vec3 normal = mat3(cam.viewMatrix) * normalize(textureLod(samplerNormal, inUV, 0.0).rgb * 2.0 - 1.0);
    vec2 size = vec2(textureSize(mirroredImage, 0));
    float meters = way * roughness * roughness;
    float radius = min(meters / pixelSize(cam.projection, viewData.z + way, size.y), MAX_RADIUS);
    if (radius < 0.5) {
        return;
    }
    vec4 sum = outMirrored;
    float weights = 1.0;
    // Every tap lies between two pixels and gets both of them.
    int taps = int(ceil(radius * 0.5));
    for (int i = 0; i < 2 * taps; i++) {
        float offset = float(i / 2) * 2.0 + 1.5;
        float share = offset / (radius + 1.0);
        vec2 at = inUV + AXIS * ((i & 1) == 0 ? offset : -offset) / size;
        vec4 other = textureLod(samplerViewPos, at, 0.0);
        float offPlane = abs(dot(other.xyz - viewData.xyz, normal));
        float weight = 2.0 * exp(-2.0 * share * share) * other.a * (1.0 - smoothstep(0.05, 0.25, offPlane));
        sum += textureLod(mirroredImage, at, 0.0) * weight;
        weights += weight;
    }
    outMirrored = sum / weights;
}
