#version 450
#extension GL_GOOGLE_include_directive : require

#include "pixel_size.glsl"

// The kernel buffer the renderer fills holds this many samples.
const int SSAO_KERNEL_SIZE = 32;
// In meters.
const float DETAIL_RADIUS = 0.2;

layout(set = 0, binding = 0) uniform sampler2D samplerViewPos;
layout(set = 0, binding = 1) uniform sampler2D samplerNormal;
layout(set = 0, binding = 2) uniform sampler2D samplerDepth;
layout(set = 0, binding = 3) uniform sampler2D ssaoNoise;

layout(set = 0, binding = 4, std140) uniform SSAOKernel {
    vec4 params; // x = radius, y = bias, z = strength
    vec4 samples[SSAO_KERNEL_SIZE];
} ssaoKernel;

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

layout (location = 0) in vec2 inUV;
layout (location = 0) out float outFragColor;

vec3 getNoise(vec2 uv) {
    // Tile the noise texture across the screen
    ivec2 texDim = textureSize(samplerViewPos, 0);
    ivec2 noiseDim = textureSize(ssaoNoise, 0);
    vec2 noiseUV = vec2(float(texDim.x)/float(noiseDim.x), float(texDim.y)/float(noiseDim.y)) * uv;
    // ssaoNoise is R32G32B32A32_SFLOAT, values already in [-1,1]
    vec3 n = texture(ssaoNoise, noiseUV).xyz;
    n.z = 0.0; // keep rotation in tangent plane
    return normalize(n);
}

// TOCHECK: not run on a GPU. The depth test used to compare against a negated
// depth and never darkened anything, so this is the first time the pass has
// an effect. Check a boot on a slab darkens the contact and that open ground
// stays bright, in both projections.
void main() {
    // The view position the geometry pass wrote: +Z into the screen, so z is
    // the positive depth the depth buffer holds too. Rebuilding it from the
    // depth would assume the rays of a perspective camera.
    vec4 viewData = texture(samplerViewPos, inUV);
    if (viewData.a < 0.5) {
        // Nothing was drawn here.
        outFragColor = 1.0;
        return;
    }
    vec3 viewPos = viewData.xyz;
    float linearDepth = viewPos.z;
    float radius = ssaoKernel.params.x;

    // Decode world-space normal → view space
    vec3 worldNormal = normalize(texture(samplerNormal, inUV).rgb * 2.0 - 1.0);
    vec3 normal = normalize(mat3(cam.viewMatrix) * worldNormal);

    vec3 randomVec = getNoise(inUV);

    // Create TBN matrix (view space)
    vec3 tangent = normalize(randomVec - normal * dot(randomVec, normal));
    vec3 bitangent = cross(tangent, normal);
    mat3 TBN = mat3(tangent, bitangent, normal);

    // Half of the samples stay close by, for a hand on a hip or a boot on the
    // ground. The others look for walls and overhangs.
    float height = float(textureSize(samplerViewPos, 0).y);
    float pixel = pixelSize(cam.projection, linearDepth, height);
    vec3 origin = viewPos + normal * pixel;
    float detail = min(radius, DETAIL_RADIUS);
    vec2 occlusion = vec2(0.0);
    vec2 validSamples = vec2(0.0);
    for (int i = 0; i < SSAO_KERNEL_SIZE; i++) {
        int scale = i & 1;
        float reach = scale == 0 ? detail : radius;
        // Spread evenly over the way, the kernel itself crowds at the start.
        float far = (float(i / 2) + 0.5) / float(SSAO_KERNEL_SIZE / 2);
        vec3 way = TBN * normalize(ssaoKernel.samples[i].xyz) * reach * far;
        vec3 samplePos = origin + way;

        // Project sample to screen UV
        vec4 offset = cam.projection * vec4(samplePos, 1.0);
        offset.xyz /= offset.w;
        offset.xy = offset.xy * 0.5 + 0.5;

        // Skip samples that fall outside the screen
        if (offset.x < 0.0 || offset.x > 1.0 || offset.y < 0.0 || offset.y > 1.0) {
            continue;
        }
        validSamples[scale] += 1.0;

        // The sample is hidden when what was drawn at its pixel is in front
        // of it. Both depths are positive. The tolerance grows with the way
        // to the sample, since bumped normals tilt the hemisphere into the
        // surface.
        float actualDepth = texture(samplerDepth, offset.xy).r;
        float tolerance = ssaoKernel.params.y + pixel + 0.1 * length(way);
        if (actualDepth + tolerance < samplePos.z) {
            occlusion[scale] += 1.0 - smoothstep(0.0, reach,
                                                 abs(linearDepth - actualDepth));
        }
    }
    vec2 open = 1.0 - occlusion / max(validSamples, vec2(1.0));
    outFragColor = pow(open.x * open.x * open.y, ssaoKernel.params.z);
}
