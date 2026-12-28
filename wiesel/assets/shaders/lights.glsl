// The lights of a frame. Define LIGHTS_SET, the descriptor set of the global
// data, before including this. The structs match scene/w_lights.h.

struct LightBase {
    vec3 position;
    float _pad0;
    vec3 color;
    float _pad1;
    float ambient;
    float diffuse;
    float specular;
    float density;
};

struct LightDirect {
    vec3 direction;
    float _pad;
    float shadowSoftness;
    int castShadows;
    LightBase base;
};

struct LightPoint {
    LightBase base;
    float constant;
    float linear;
    float exp;
    float range;
    int castShadows;
};

const int MAX_LIGHTS = 16;
layout(set = LIGHTS_SET, binding = 0) uniform LightsBufferObject {
    int directLightCount;
    int pointLightCount;
    float clusterStart;
    float clusterScale;
    LightDirect directLights[MAX_LIGHTS];
} lights;

layout(set = LIGHTS_SET, binding = 4, std430) readonly buffer PointLights {
    LightPoint pointLights[];
};

// For every cell of the view where its list starts and how long it is, the
// same for the lights of all cells, then the lists. See LightClusters.
layout(set = LIGHTS_SET, binding = 5, std430) readonly buffer LightClusters {
    uint clusterWords[];
};

const uvec3 CLUSTERS = uvec3(16, 9, 24);

// The point lights that may reach a pixel: start and length of two lists.
struct PointList {
    uvec2 cell;
    uvec2 everywhere;
    uint count;
};

// place goes from 0 to 1 across the screen, depth is the distance along the
// view.
PointList pointLightsAt(vec2 place, float depth) {
    float slice = depth > lights.clusterStart
        ? log(depth / lights.clusterStart) * lights.clusterScale : 0.0;
    uvec3 at = uvec3(clamp(vec3(place * vec2(CLUSTERS.xy), slice),
                           vec3(0.0), vec3(CLUSTERS) - 1.0));
    uint cell = 2 * ((at.z * CLUSTERS.y + at.y) * CLUSTERS.x + at.x);
    uint last = 2 * CLUSTERS.x * CLUSTERS.y * CLUSTERS.z;
    PointList list;
    list.cell = uvec2(clusterWords[cell], clusterWords[cell + 1]);
    list.everywhere = uvec2(clusterWords[last], clusterWords[last + 1]);
    list.count = list.cell.y + list.everywhere.y;
    return list;
}

// Which light of the frame is the nth of a list.
uint pointLightIndex(PointList list, uint n) {
    return n < list.cell.y ? clusterWords[list.cell.x + n]
                           : clusterWords[list.everywhere.x + n - list.cell.y];
}

// How much of a point light arrives. Fades to nothing at its range.
float pointAttenuation(LightPoint light, float dist) {
    float share = dist / light.range;
    float window = clamp(1.0 - share * share * share * share, 0.0, 1.0);
    return window * window /
        (light.constant + light.linear * dist + light.exp * dist * dist);
}

// The surface a light falls on.
struct LitSurface {
    vec3 normal;
    vec3 toEye;
    vec3 diffuse;
    vec3 mirrored; // the share it mirrors head on
    float metallic;
    float shininess;
};

LitSurface litSurface(vec3 normal, vec3 toEye, vec3 albedo, float specular, float roughness, float metallic) {
    LitSurface s;
    s.normal = normal;
    s.toEye = toEye;
    s.diffuse = albedo * (1.0 - metallic);
    // Other materials mirror about 4 %, metals their own color.
    s.mirrored = mix(vec3(0.04 * specular), albedo, metallic);
    s.metallic = metallic;
    // Rough surfaces have broad, dim highlights.
    s.shininess = max(2.0, pow(2.0, 10.0 * (1.0 - roughness)));
    return s;
}

// How much of a light the surface sends to the eye, before color and distance.
vec3 reflectLight(LitSurface s, LightBase light, vec3 toLight) {
    float facing = dot(s.normal, toLight);
    if (facing <= 0.0) {
        return vec3(0.0);
    }
    vec3 halfway = toLight + s.toEye;
    halfway /= max(length(halfway), 1e-4);
    // Rounding takes a cosine past 1 now and then, and the power of a negative
    // number is none: the pixel would turn black.
    float normalHalf = clamp(dot(s.normal, halfway), 0.0, 1.0);
    float eyeHalf = clamp(dot(s.toEye, halfway), 0.0, 1.0);
    vec3 fresnel = s.mirrored + (1.0 - s.mirrored) * pow(1.0 - eyeHalf, 5.0);
    float highlight = pow(normalHalf, s.shininess) * (s.shininess + 2.0) / 8.0;
    return (1.0 - fresnel) * (1.0 - s.metallic) * s.diffuse * light.diffuse * facing
        + fresnel * highlight * light.specular;
}
