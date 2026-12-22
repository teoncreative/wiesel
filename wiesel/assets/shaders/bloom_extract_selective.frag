#version 450

// Bloom input for the selective mode: only what asked for it glows, however
// bright the rest of the picture is.
//
// Opaque meshes ask per pixel: a surface shader sets Surface.glow, which the
// geometry pass keeps in the alpha of the normal buffer. What is laid over
// them asks too, and its pass writes what it sends here to a layer of its
// own: transparent meshes through Surface.glow, particles and ribbons per
// effect and per line.
//
// The scene color already holds those layers. Over a marked opaque mesh, a
// transparent mesh or an effect that does not glow therefore still adds a
// little to the mesh's glow, and a marked additive effect counts twice.
// TOCHECK: not run on a GPU. Of two equally bright meshes, opaque or
// transparent, and of two equally bright effects, only the marked one should
// get a halo. A marked trail should keep its halo against a white surface
// and lose it behind a wall.

layout(location = 0) in vec2 inUV;
layout(location = 0) out vec4 outColor;

layout(set = 0, binding = 0) uniform sampler2D inputImage;
layout(set = 0, binding = 1) uniform sampler2D meshGlow;
// The layers, back to front. Premultiplied, alpha is how much a layer
// covers. Unused when its flag is 0, but something is always bound.
layout(set = 1, binding = 0) uniform sampler2D transparentGlow;
layout(set = 2, binding = 0) uniform sampler2D effectsGlow;

layout(push_constant) uniform BloomParams {
    float clampValue;
    float hasTransparent;
    float hasEffects;
};

// A layer hides that much of the glow behind it and adds its own.
vec3 layOver(vec3 color, vec4 layer) {
    return color * (1.0 - layer.a) + min(layer.rgb, vec3(clampValue));
}

void main() {
    vec3 scene = min(texture(inputImage, inUV).rgb, vec3(clampValue));
    vec3 color = scene * texture(meshGlow, inUV).a;

    if (hasTransparent > 0.5) {
        color = layOver(color, texture(transparentGlow, inUV));
    }
    if (hasEffects > 0.5) {
        color = layOver(color, texture(effectsGlow, inUV));
    }
    outColor = vec4(color, 1.0);
}
