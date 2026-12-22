#version 450
#extension GL_GOOGLE_include_directive : require

#include "material_flags.glsl"

layout(set = 0, binding = 1) uniform sampler2D baseTexture;
layout(set = 0, binding = 5) uniform sampler2D albedoMap;
layout (set = 0, binding = 8) uniform sampler2D opacityMap;

layout(location = 0) in vec2 inUV;
layout(location = 1) in flat uint inFlags;

void main()
{
    float alpha = 1.0;
    if ((inFlags & kMaterialFlagHasTexture) > 0) {
        alpha = texture(baseTexture, inUV).a;
    } else if ((inFlags & kMaterialFlagHasAlbedoMap) > 0) {
        alpha = texture(albedoMap, inUV).a;
    }
    if ((inFlags & kMaterialFlagHasOpacityMap) > 0) {
        alpha *= texture(opacityMap, inUV).a;
    }
    if (alpha < 0.5) {
        discard;
    }
}