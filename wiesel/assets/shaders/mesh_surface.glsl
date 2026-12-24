// Shared by the mesh fragment shaders, geometry_shader.frag and
// transparency_shader.frag. Included after their samplers, inputs and the
// Camera block, which it reads.
//
// A material's surface shader (.wshader) is pasted in right after this file
// and has to define
//
//     void surface(inout Surface s, in SurfaceInput i)
//
// It gets the surface the material would draw on its own and may change any
// field. Shadow passes do not run it.

#include "view_direction.glsl"

#include "material_flags.glsl"

#include "color_space.glsl"

struct Surface {
    vec3 albedo;      // base color in linear light, see toLinear()
    float alpha;      // cut out below 0.5 when opaque, blended when transparent
    vec3 normal;      // world space, normalized
    float roughness;
    float metallic;
    float specular;
    float emissive;   // adds albedo * emissive on top of the lighting
    float glow;       // 0 to 1: how much of the lit result feeds bloom when
                      // the selective bloom mode is on
};

struct SurfaceInput {
    vec2 uv;
    vec3 worldPos;
    vec3 viewDir;       // surface to camera, world space
    vec3 vertexNormal;  // world space, before normal mapping
    vec3 vertexColor;
    vec4 params;        // per entity: the material's Shader Params or a script's
    float time;         // seconds since the engine started
};

Surface baseSurface() {
    vec4 baseColor = vec4(1.0);
    if ((inFlags & kMaterialFlagHasTexture) > 0) {
        baseColor = texture(baseTexture, inUV);
    } else if ((inFlags & kMaterialFlagHasAlbedoMap) > 0) {
        baseColor = texture(albedoMap, inUV);
    } else if ((inFlags & kMaterialFlagHasOpacityMap) > 0) {
        baseColor = texture(opacityMap, inUV);
    }
    baseColor *= inColorTint;

    Surface s;
    s.albedo = inColor * baseColor.rgb;
    s.alpha = baseColor.a;
    s.emissive = 0.0;
    s.glow = 0.0;

    // materialParams: x=roughness, y=metallic, z=specular. With a map the
    // parameter scales the texture, without one it is the value itself.
    s.roughness = inMaterialParams.x;
    if ((inFlags & kMaterialFlagHasRoughnessMap) > 0) {
        s.roughness *= texture(roughnessMap, inUV).r;
    }
    s.metallic = inMaterialParams.y;
    if ((inFlags & kMaterialFlagHasMetallicMap) > 0) {
        s.metallic *= texture(metallicMap, inUV).r;
    }
    s.specular = inMaterialParams.z;
    if ((inFlags & kMaterialFlagHasSpecularMap) > 0) {
        s.specular *= texture(specularMap, inUV).r;
    }

    s.normal = normalize(inNormal);
    if ((inFlags & kMaterialFlagHasNormalMap) > 0) {
        vec3 localNormal = 2.0 * texture(normalMap, inUV).rgb - 1.0;
        s.normal = normalize(inTBN * localNormal);
    }
    if (!gl_FrontFacing) {
        s.normal = -s.normal;
    }
    return s;
}

SurfaceInput surfaceInput() {
    SurfaceInput i;
    i.uv = inUV;
    i.worldPos = inWorldPos;
    i.viewDir = viewDirection(cam.viewMatrix, cam.projection, cam.position, inWorldPos);
    i.vertexNormal = normalize(inNormal);
    i.vertexColor = inColor;
    i.params = inShaderParams;
    i.time = cam.time;
    return i;
}
