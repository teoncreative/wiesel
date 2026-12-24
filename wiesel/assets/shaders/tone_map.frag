#version 450
#extension GL_GOOGLE_include_directive : require

#include "color_space.glsl"

layout(set = 0, binding = 0) uniform sampler2D sceneImage;

layout(location = 0) in vec2 inUV;
layout(location = 0) out vec4 fragColor;

layout(push_constant) uniform ToneMapParams {
    float exposure;
    int raw;
};

// The shoulder of the Khronos PBR neutral tone mapper: colors stay exactly as
// painted up to kStart, brighter ones are compressed and fade towards white.
const float kStart = 0.76;
const float kDesaturation = 0.15;

vec3 compress(vec3 c) {
    float peak = max(c.r, max(c.g, c.b));
    if (peak < kStart) {
        return c;
    }
    float d = 1.0 - kStart;
    float to = 1.0 - d * d / (peak + d - kStart);
    float fade = 1.0 - 1.0 / (kDesaturation * (peak - to) + 1.0);
    return mix(c * to / peak, vec3(to), fade);
}

void main() {
    vec4 scene = texture(sceneImage, inUV);
    if (raw != 0) {
        fragColor = scene;
        return;
    }
    vec3 c = toSrgb(compress(max(scene.rgb, vec3(0.0)) * exposure));
    // Half a step of noise keeps dark gradients from banding in 8 bits.
    float noise = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    fragColor = vec4(c + (noise - 0.5) / 255.0, scene.a);
}
