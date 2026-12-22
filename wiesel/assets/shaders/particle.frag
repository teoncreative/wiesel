#version 450
#extension GL_GOOGLE_include_directive : require

// Shared by billboard particles and trail ribbons. Output is premultiplied,
// so alpha and additive particles go through one blend state: additive ones
// keep their color and write no coverage.

layout(set = 2, binding = 0) uniform sampler2D particleTexture;
// G-buffer view-space position. Alpha is 0 where nothing was drawn.
layout(set = 3, binding = 0) uniform sampler2D sceneViewPos;

#include "particle_push.glsl"

layout(location = 0) in vec2 inUV;
layout(location = 1) in vec4 inColor;
layout(location = 2) in float inViewDepth;

layout(location = 0) out vec4 outFragColor;
#ifdef USE_GLOW_TARGET
// What the effect sends to bloom in its selective mode. It carries the same
// coverage as the color, so an effect that does not glow hides the glow of
// the ones behind it.
layout(location = 1) out vec4 outGlow;
#endif

void main() {
    vec4 texel = texture(particleTexture, inUV);
    float alpha = texel.a * inColor.a;
    vec3 color = texel.rgb * inColor.rgb;
    // A premultiplied texture already carries its own alpha in the color.
    color *= pc.premultiplied > 0.5 ? inColor.a : alpha;

    if (pc.softDistance > 0.0) {
        vec4 scene = texelFetch(sceneViewPos, ivec2(gl_FragCoord.xy), 0);
        if (scene.a > 0.0) {
            float fade = clamp((abs(scene.z) - inViewDepth) / pc.softDistance, 0.0, 1.0);
            color *= fade;
            alpha *= fade;
        }
    }

    float coverage = alpha * (1.0 - pc.additive);
    outFragColor = vec4(color, coverage);
#ifdef USE_GLOW_TARGET
    outGlow = vec4(color * pc.glow, coverage);
#endif
}
