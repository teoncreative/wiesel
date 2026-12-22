#version 450

// The kernel buffer the renderer fills holds this many samples.
const int SSAO_KERNEL_SIZE = 32;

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

    // Calculate occlusion
    float occlusion = 0.0;
    int validSamples = 0;
    // A pixel covers more of a surface the further away it is, so the
    // tolerance grows with the distance.
    float bias = ssaoKernel.params.y * (1.0 + 0.5 * linearDepth);
    for(int i = 0; i < SSAO_KERNEL_SIZE; i++) {
        vec3 samplePos = viewPos + TBN * ssaoKernel.samples[i].xyz * radius;

        // Project sample to screen UV
        vec4 offset = cam.projection * vec4(samplePos, 1.0);
        offset.xyz /= offset.w;
        offset.xy = offset.xy * 0.5 + 0.5;

        // Skip samples that fall outside the screen
        if (offset.x < 0.0 || offset.x > 1.0 || offset.y < 0.0 || offset.y > 1.0) {
            continue;
        }
        validSamples++;

        // The sample is hidden when what was drawn at its pixel is in front
        // of it. Both depths are positive.
        float actualDepth = texture(samplerDepth, offset.xy).r;

        float rangeCheck = 1.0 - smoothstep(0.0, radius,
                                           abs(linearDepth - actualDepth));
        if (actualDepth + bias < samplePos.z) {
            occlusion += rangeCheck;
        }
    }
    occlusion = 1.0 - (occlusion / max(float(validSamples), 1.0));
    outFragColor = pow(occlusion, ssaoKernel.params.z);
}
