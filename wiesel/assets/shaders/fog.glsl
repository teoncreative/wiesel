// The fog of a frame. Define FOG_SET, its descriptor set, before including
// this. Matches FogUniformData in scene/w_fog.h.

const int MAX_FOG_VOLUMES = 32;

struct FogVolume {
    mat4 toBox;        // the box goes from -1 to 1
    vec4 colorDensity; // density per meter in a
    vec4 softness;     // per axis, as a share of half the box
};

layout(set = FOG_SET, binding = 0, std140) uniform Fog {
    vec4 colorDensity;
    vec4 layer; // height, softness, noise strength, largest opacity
    vec4 noise; // how far it has drifted, and 1 / size, in patches
    uint volumeCount;
    uint steps;
    FogVolume volumes[MAX_FOG_VOLUMES];
} fog;

// A number from 0 to 1 for every corner of a grid that repeats after 256.
float gridValue(ivec3 corner) {
    uvec3 c = uvec3(corner & 255);
    uint n = c.x * 1597334677u ^ c.y * 3812015801u ^ c.z * 2798796415u;
    n = (n ^ (n >> 15)) * 2246822519u;
    return float((n ^ (n >> 13)) & 65535u) / 65535.0;
}

float smoothNoise(vec3 p) {
    ivec3 cell = ivec3(floor(p));
    vec3 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    vec4 low = vec4(gridValue(cell), gridValue(cell + ivec3(1, 0, 0)),
                    gridValue(cell + ivec3(0, 1, 0)), gridValue(cell + ivec3(1, 1, 0)));
    vec4 high = vec4(gridValue(cell + ivec3(0, 0, 1)), gridValue(cell + ivec3(1, 0, 1)),
                     gridValue(cell + ivec3(0, 1, 1)), gridValue(cell + ivec3(1, 1, 1)));
    vec4 z = mix(low, high, f.z);
    vec2 y = mix(z.xy, z.zw, f.y);
    return mix(y.x, y.y, f.x);
}

// How dense the patches are around a point, 1 on average.
float fogPatches(vec3 p) {
    float strength = fog.layer.z;
    if (strength <= 0.0) {
        return 1.0;
    }
    vec3 at = p * fog.noise.w - fog.noise.xyz;
    float n = smoothNoise(at) * 0.65 + smoothNoise(at * 2.0 + 17.0) * 0.35;
    return mix(1.0, 2.0 * smoothstep(0.25, 0.75, n), strength);
}

// Density per meter in a, and the color it has there.
vec4 fogAt(vec3 p) {
    float layer = fog.colorDensity.a * smoothstep(0.0, 1.0, (fog.layer.x - p.y) / fog.layer.y);
    vec4 sum = vec4(fog.colorDensity.rgb, 1.0) * layer;
    for (uint i = 0; i < fog.volumeCount; i++) {
        vec3 inside = 1.0 - abs((fog.volumes[i].toBox * vec4(p, 1.0)).xyz);
        if (min(inside.x, min(inside.y, inside.z)) <= 0.0) {
            continue;
        }
        vec3 edge = smoothstep(vec3(0.0), vec3(1.0), inside / fog.volumes[i].softness.xyz);
        float density = fog.volumes[i].colorDensity.a * edge.x * edge.y * edge.z;
        sum += vec4(fog.volumes[i].colorDensity.rgb, 1.0) * density;
    }
    if (sum.a <= 1e-5) {
        return vec4(0.0);
    }
    return vec4(sum.rgb / sum.a, sum.a * fogPatches(p));
}

// The part of a ray, from 0 to `reach`, that has any fog. Empty when the end
// is not behind the start.
vec2 fogReach(vec3 origin, vec3 way, float reach) {
    vec2 all = vec2(reach, 0.0);
    if (fog.colorDensity.a > 0.0) {
        vec2 span = vec2(0.0, reach);
        float above = origin.y - fog.layer.x;
        if (abs(way.y) < 1e-5) {
            span.y = above < 0.0 ? reach : 0.0;
        } else {
            float crossing = -above / way.y;
            if (way.y < 0.0) {
                span.x = max(crossing, 0.0);
            } else {
                span.y = min(crossing, reach);
            }
        }
        if (span.y > span.x) {
            all = vec2(min(all.x, span.x), max(all.y, span.y));
        }
    }
    for (uint i = 0; i < fog.volumeCount; i++) {
        vec3 from = (fog.volumes[i].toBox * vec4(origin, 1.0)).xyz;
        vec3 along = mat3(fog.volumes[i].toBox) * way;
        along = mix(along, vec3(1e-6), lessThan(abs(along), vec3(1e-6)));
        vec3 a = (-1.0 - from) / along;
        vec3 b = (1.0 - from) / along;
        vec3 low = min(a, b);
        vec3 high = max(a, b);
        vec2 span = vec2(max(max(low.x, max(low.y, low.z)), 0.0),
                         min(min(high.x, min(high.y, high.z)), reach));
        if (span.y > span.x) {
            all = vec2(min(all.x, span.x), max(all.y, span.y));
        }
    }
    return all;
}
