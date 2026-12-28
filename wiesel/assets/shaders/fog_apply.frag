#version 450

// Brings the fog to the size of the scene. A pixel takes it from the small
// pixels around it that show something equally far away, so that none of the
// ground's fog runs over the edge of what stands in front.

layout(set = 0, binding = 0) uniform sampler2D samplerViewPos;

layout(set = 1, binding = 0) uniform sampler2D fogImage;

layout(location = 0) in vec2 inUV;
layout(location = 0) out vec4 outFog;

float depthAt(vec2 uv) {
    vec4 viewData = textureLod(samplerViewPos, uv, 0.0);
    return viewData.a < 0.5 ? 1e4 : viewData.z;
}

void main() {
    vec2 size = vec2(textureSize(fogImage, 0));
    vec2 place = inUV * size - 0.5;
    vec2 first = floor(place);
    vec2 share = place - first;
    float depth = depthAt(inUV);
    vec4 sum = vec4(0.0);
    float weights = 0.0;
    for (int i = 0; i < 4; i++) {
        vec2 corner = vec2(i & 1, i >> 1);
        vec2 uv = (first + corner + 0.5) / size;
        vec2 near = mix(1.0 - share, share, corner);
        float apart = abs(depthAt(uv) - depth) / (0.02 * depth + 0.05);
        // Never nothing, for a pixel unlike all of its neighbors.
        float weight = (near.x * near.y + 1e-3) / (1e-3 + apart * apart);
        sum += texelFetch(fogImage, clamp(ivec2(first + corner), ivec2(0), ivec2(size) - 1), 0) * weight;
        weights += weight;
    }
    outFog = sum / weights;
}
