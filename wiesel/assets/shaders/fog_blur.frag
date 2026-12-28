#version 450

// Smooths the fog where neighbors look about equally far, which takes the
// noise of the march out and leaves the edges of what stands in it.

layout(set = 0, binding = 0) uniform sampler2D samplerViewPos;

layout(set = 1, binding = 0) uniform sampler2D fogImage;

layout(location = 0) in vec2 inUV;
layout(location = 0) out vec4 outFog;

#ifdef BLUR_VERTICAL
const vec2 AXIS = vec2(0.0, 1.0);
#else
const vec2 AXIS = vec2(1.0, 0.0);
#endif
const int RADIUS = 4;

float depthAt(vec2 uv) {
    vec4 viewData = textureLod(samplerViewPos, uv, 0.0);
    return viewData.a < 0.5 ? 1e4 : viewData.z;
}

void main() {
    vec2 texel = AXIS / vec2(textureSize(fogImage, 0));
    float depth = depthAt(inUV);
    vec4 sum = textureLod(fogImage, inUV, 0.0);
    float weights = 1.0;
    for (int i = -RADIUS; i <= RADIUS; i++) {
        if (i == 0) {
            continue;
        }
        vec2 at = inUV + texel * float(i);
        // The ground gets farther away from pixel to pixel, a step does it all
        // at once.
        float apart = abs(depthAt(at) - depth) / (0.02 * depth * float(abs(i)) + 0.05);
        float weight = exp(-float(i * i) / 10.0 - apart * apart);
        sum += textureLod(fogImage, at, 0.0) * weight;
        weights += weight;
    }
    outFog = sum / weights;
}
