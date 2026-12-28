#version 450
#extension GL_GOOGLE_include_directive : require

#include "noise.glsl"
#include "pixel_size.glsl"

// Follows the mirrored view of every pixel through what is on the screen.

layout(set = 0, binding = 0) uniform sampler2D samplerViewPos;
layout(set = 0, binding = 1) uniform sampler2D samplerWorldPos;
layout(set = 0, binding = 2) uniform sampler2D samplerDepth;
layout(set = 0, binding = 3) uniform sampler2D samplerNormal;
layout(set = 0, binding = 4) uniform sampler2D samplerAlbedo;
layout(set = 0, binding = 5) uniform sampler2D samplerMaterial;

layout(set = 1, binding = 0) uniform sampler2D litScene;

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

#include "reflection_params.glsl"

layout(location = 0) in vec2 inUV;

// What is mirrored, and how sure that is.
layout(location = 0) out vec4 outMirrored;
// How far away that is, in meters.
layout(location = 1) out float outWay;

const int MAX_STEPS = 64;
const float PIXELS_PER_STEP = 5.0;
const int REFINE_STEPS = 6;
// How deep everything on the screen is taken to be, in meters.
const float THICKNESS = 0.6;

struct Ray {
    vec2 from;
    vec2 way;
    vec2 inverse; // 1 / w at both ends
    vec2 depth;   // depth / w at both ends
};

// Depth of the ray at a share of its way across the screen.
float rayDepth(Ray ray, float t) {
    return mix(ray.depth.x, ray.depth.y, t) / mix(ray.inverse.x, ray.inverse.y, t);
}

void main() {
    outMirrored = vec4(0.0);
    outWay = 0.0;
    vec4 viewData = textureLod(samplerViewPos, inUV, 0.0);
    float roughness = textureLod(samplerMaterial, inUV, 0.0).g;
    if (viewData.a < 0.5 || roughness >= params.maxRoughness) {
        return;
    }
    vec3 viewPos = viewData.xyz;
    vec3 worldNormal = normalize(textureLod(samplerNormal, inUV, 0.0).rgb * 2.0 - 1.0);
    vec3 normal = normalize(mat3(cam.viewMatrix) * worldNormal);
    vec3 look = cam.projection[3][3] == 1.0 ? vec3(0.0, 0.0, 1.0) : normalize(viewPos);
    vec3 direction = reflect(look, normal);

    vec2 size = vec2(textureSize(samplerDepth, 0));
    vec3 start = viewPos + normal * pixelSize(cam.projection, viewPos.z, size.y) * 2.0;
    float reach = params.reach;
    if (start.z + direction.z * reach < cam.near) {
        reach = (cam.near - start.z) / direction.z;
    }
    vec4 clipStart = cam.projection * vec4(start, 1.0);
    vec4 clipEnd = cam.projection * vec4(start + direction * reach, 1.0);
    Ray ray;
    ray.inverse = 1.0 / vec2(clipStart.w, clipEnd.w);
    ray.depth = vec2(start.z, start.z + direction.z * reach) * ray.inverse;
    ray.from = clipStart.xy * ray.inverse.x * 0.5 + 0.5;
    ray.way = clipEnd.xy * ray.inverse.y * 0.5 + 0.5 - ray.from;

    // Up to where it leaves the screen.
    vec2 room = mix(ray.from, 1.0 - ray.from, step(0.0, ray.way)) / max(abs(ray.way), vec2(1e-6));
    float end = min(1.0, min(room.x, room.y));
    float pixels = length(ray.way * size) * end;
    int steps = clamp(int(pixels / PIXELS_PER_STEP), 4, MAX_STEPS);

    float jitter = interleavedGradientNoise(gl_FragCoord.xy);
    float before = 0.0;
    float depthBefore = start.z;
    for (int i = 0; i < steps; i++) {
        float t = end * (float(i) + 0.5 + 0.5 * jitter) / float(steps);
        float depth = rayDepth(ray, t);
        float seen = textureLod(samplerDepth, ray.from + ray.way * t, 0.0).r;
        if (seen > 0.0 && depth > seen && min(depth, depthBefore) < seen + THICKNESS) {
            float low = before;
            float high = t;
            for (int k = 0; k < REFINE_STEPS; k++) {
                float middle = (low + high) * 0.5;
                float there = textureLod(samplerDepth, ray.from + ray.way * middle, 0.0).r;
                if (there > 0.0 && rayDepth(ray, middle) > there) {
                    high = middle;
                } else {
                    low = middle;
                }
            }
            vec2 at = ray.from + ray.way * high;
            seen = textureLod(samplerDepth, at, 0.0).r;
            vec3 facing = textureLod(samplerNormal, at, 0.0).rgb * 2.0 - 1.0;
            // Not when it only passed behind something, or hit a back.
            float behind = abs(rayDepth(ray, high) - seen);
            if (behind < THICKNESS * 0.5 &&
                dot(mat3(cam.viewMatrix) * facing, direction) < 0.0) {
                vec3 hit = textureLod(samplerViewPos, at, 0.0).xyz;
                float way = distance(hit, viewPos);
                vec2 border = smoothstep(vec2(0.0), vec2(0.08), at) *
                    smoothstep(vec2(0.0), vec2(0.08), 1.0 - at);
                float sure = border.x * border.y * (1.0 - smoothstep(0.7, 1.0, way / params.reach)) *
                    (1.0 - smoothstep(0.1, THICKNESS * 0.5, behind));
                outMirrored = vec4(textureLod(litScene, at, 0.0).rgb * sure, sure);
                outWay = way;
                return;
            }
        }
        before = t;
        depthBefore = depth;
    }
}
