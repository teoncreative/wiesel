#version 450
#extension GL_GOOGLE_include_directive : require

#include "noise.glsl"
#include "view_direction.glsl"

// Follows the way from the eye to what a pixel shows and gathers the light the
// fog on it sends back. The result covers the scene like a layer: light in
// rgb, how much is covered in a.

#define SHADOW_MAP_CASCADE_COUNT 4

layout(set = 0, binding = 0) uniform sampler2D samplerViewPos;
layout(set = 0, binding = 1) uniform sampler2D samplerWorldPos;

#define FOG_SET 1
#include "fog.glsl"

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
layout(set = 3, binding = 0) uniform samplerCube irradianceMap;
#endif

layout(location = 0) in vec2 inUV;
layout(location = 0) out vec4 outFog;

// Fog behind this is not told apart from the sky.
const float LONGEST_WAY = 300.0;
// Fog sends light on in all directions, a surface only to one side. This makes
// white fog about as bright as a white wall next to it.
const float SCATTERED = 0.5;

// How much of the sun arrives at a point in the air.
float sunShadow(vec3 p, float depth) {
    if (shadowMatrices.enableShadows == 0) {
        return 1.0;
    }
    uint cascade = 0;
    for (uint i = 0; i < SHADOW_MAP_CASCADE_COUNT - 1; ++i) {
        if (depth > cam.cascadeSplits[i]) {
            cascade = i + 1;
        }
    }
    vec4 at = shadowMatrices.viewProjectionMatrix[cascade] * vec4(p, 1.0);
    at /= at.w;
    vec2 uv = at.xy * 0.5 + 0.5;
    if (any(lessThan(vec3(uv, at.z), vec3(0.0))) || any(greaterThan(vec3(uv, at.z), vec3(1.0)))) {
        return 1.0;
    }
    return texture(shadowMap, vec4(uv, float(cascade), at.z));
}

vec3 lightAt(vec3 p, vec3 around) {
    vec3 sum = around;
    float depth = (cam.viewMatrix * vec4(p, 1.0)).z;
    for (int i = 0; i < lights.directLightCount; i++) {
        LightDirect light = lights.directLights[i];
        // The first one that casts shadows is the sun and has the cascades.
        float arrives = i == 0 && light.castShadows != 0 ? sunShadow(p, depth) : 1.0;
        sum += (light.base.ambient + light.base.diffuse * arrives * SCATTERED)
            * light.base.color * light.base.density;
    }
    PointList near = pointLightsAt(inUV, depth);
    for (uint n = 0; n < near.count; n++) {
        LightPoint light = pointLights[pointLightIndex(near, n)];
        float atten = pointAttenuation(light, distance(light.base.position, p));
        sum += (light.base.ambient + light.base.diffuse * SCATTERED) * atten
            * light.base.color * light.base.density;
    }
    return sum;
}

void main() {
    outFog = vec4(0.0);
    vec4 viewData = textureLod(samplerViewPos, inUV, 0.0);
    bool flatView = cam.projection[3][3] == 1.0;
    mat3 toWorld = transpose(mat3(cam.viewMatrix));

    // From where to where, and how far.
    vec3 origin;
    vec3 way;
    float reach;
    if (viewData.a >= 0.5) {
        vec3 target = textureLod(samplerWorldPos, inUV, 0.0).rgb;
        way = -viewDirection(cam.viewMatrix, cam.projection, cam.position, target);
        reach = flatView ? viewData.z : distance(target, cam.position);
        origin = target - way * reach;
    } else {
        vec4 behind = cam.invProjection * vec4(inUV * 2.0 - 1.0, 1.0, 1.0);
        behind /= behind.w;
        way = normalize(toWorld * (flatView ? vec3(0.0, 0.0, 1.0) : behind.xyz));
        origin = cam.position + (flatView ? toWorld * vec3(behind.xy, 0.0) : vec3(0.0));
        reach = LONGEST_WAY;
    }

    vec2 span = fogReach(origin, way, min(reach, LONGEST_WAY));
    float total = span.y - span.x;
    if (total <= 0.0) {
        return;
    }

#ifdef USE_IBL
    vec3 around = 0.5 * (textureLod(irradianceMap, vec3(0.0, 1.0, 0.0), 0.0).rgb
        + textureLod(irradianceMap, -way, 0.0).rgb) * cam.ambient.w;
#else
    vec3 around = cam.ambient.rgb * cam.ambient.w;
#endif

    // Steps get longer with the distance, evenly for a short way.
    float bend = clamp(total / 20.0, 0.0, 6.0);
    float jitter = interleavedGradientNoise(gl_FragCoord.xy);
    float count = float(fog.steps);
    float through = 1.0; // share of the light behind that still gets here
    vec3 light = vec3(0.0);
    float edge = 0.0;
    for (uint i = 0; i < fog.steps; i++) {
        float share = float(i + 1) / count;
        float next = total * share * (1.0 + bend * share) / (1.0 + bend);
        float stepLength = next - edge;
        vec3 p = origin + way * (span.x + edge + stepLength * jitter);
        edge = next;
        vec4 here = fogAt(p);
        if (here.a <= 0.0) {
            continue;
        }
        float covered = 1.0 - exp(-here.a * stepLength);
        light += through * covered * here.rgb * lightAt(p, around);
        through *= 1.0 - covered;
        if (through < 0.01) {
            break;
        }
    }

    float covers = 1.0 - through;
    if (covers <= 0.0) {
        return;
    }
    // Comes close to the largest opacity instead of stopping at it, which
    // would show as a line.
    float largest = max(fog.layer.w, 1e-3);
    float limited = largest * (1.0 - exp(-covers / largest)) / (1.0 - exp(-1.0 / largest));
    outFog = vec4(light * (limited / covers), limited);
}
