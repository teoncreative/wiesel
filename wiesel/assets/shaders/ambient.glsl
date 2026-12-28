// The light around everything: the sky, or one color. Needs `cam`, and with
// USE_IBL the maps of the sky.

// How much of the surroundings a surface mirrors. A rough one does not turn
// into a mirror at flat angles.
vec3 ambientReflectance(vec3 F0, float roughness, float NdotV) {
#ifdef USE_IBL
    vec2 brdf = texture(brdfLUT, vec2(NdotV, roughness)).rg;
#else
    // Karis' fit of the same table.
    vec4 r = roughness * vec4(-1.0, -0.0275, -0.572, 0.022) + vec4(1.0, 0.0425, 1.04, -0.04);
    float a = min(r.x * r.x, exp2(-9.28 * NdotV)) * r.x + r.y;
    vec2 brdf = vec2(-1.04, 1.04) * a + r.zw;
#endif
    return F0 * brdf.x + brdf.y;
}

// What a surface mirrors of it.
vec3 mirroredAmbient(vec3 normal, vec3 viewDir, float roughness) {
#ifdef USE_IBL
    const float MAX_REFLECTION_LOD = 4.0;
    return textureLod(prefilterMap, reflect(-viewDir, normal), roughness * MAX_REFLECTION_LOD).rgb * cam.ambient.w;
#else
    return cam.ambient.rgb * cam.ambient.w;
#endif
}

vec3 ambientLight(vec3 normal, vec3 viewDir, vec3 diffuseColor, vec3 F0, float roughness, float metallic) {
    vec3 reflectance = ambientReflectance(F0, roughness, max(dot(normal, viewDir), 0.0));
    vec3 diffuse = (1.0 - reflectance) * (1.0 - metallic) * diffuseColor;
#ifdef USE_IBL
    vec3 around = texture(irradianceMap, normal).rgb * cam.ambient.w;
#else
    vec3 around = cam.ambient.rgb * cam.ambient.w;
#endif
    return diffuse * around + reflectance * mirroredAmbient(normal, viewDir, roughness);
}
