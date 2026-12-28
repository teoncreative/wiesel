#version 450

layout(location = 0) in vec2 inUV;
layout(location = 0) out vec4 outColor;

layout(set = 0, binding = 0) uniform sampler2D currentImage;
layout(set = 0, binding = 1) uniform sampler2D historyImage;
layout(set = 0, binding = 2) uniform sampler2D depthImage;

layout(set = 1, binding = 1, std140) uniform Camera {
    mat4 viewMatrix;
    mat4 projection;
    mat4 invProjection;
    vec3 position;
    float _pad0;
    float near;
    float far;
    vec4 cascadeSplits;
    int enableSSAO;
    int debugCascades;
    mat4 prevViewProjection;
    vec2 taaJitterOffset;
    vec4 ambient; // xyz=color, w=intensity
} cam;

const float BLEND_FACTOR = 0.9;

vec3 RGB2YCoCg(vec3 rgb) {
    return vec3(
         0.25 * rgb.r + 0.5 * rgb.g + 0.25 * rgb.b,
         0.5  * rgb.r                - 0.5  * rgb.b,
        -0.25 * rgb.r + 0.5 * rgb.g - 0.25 * rgb.b
    );
}

vec3 YCoCg2RGB(vec3 ycocg) {
    return vec3(
        ycocg.x + ycocg.y - ycocg.z,
        ycocg.x            + ycocg.z,
        ycocg.x - ycocg.y - ycocg.z
    );
}

vec3 clipAABB(vec3 aabbMin, vec3 aabbMax, vec3 history) {
    vec3 center = 0.5 * (aabbMax + aabbMin);
    vec3 extent = 0.5 * (aabbMax - aabbMin) + 0.001;
    vec3 offset = history - center;
    vec3 ts = abs(offset / extent);
    float t = max(ts.x, max(ts.y, ts.z));
    if (t > 1.0)
        return center + offset / t;
    return history;
}

// How far away a point of the picture is. The sky has no depth.
float depthAt(vec2 uv) {
    float depth = texture(depthImage, uv).r;
    return depth > 0.0 ? depth : cam.far;
}

// The place and depth of the nearest point around a pixel. An edge moves with
// the object in front.
vec3 nearestAround(vec2 uv, vec2 texelSize) {
    vec3 best = vec3(uv, depthAt(uv));
    for (int y = -1; y <= 1; y++) {
        for (int x = -1; x <= 1; x++) {
            vec2 sampleUV = uv + vec2(x, y) * texelSize;
            float depth = depthAt(sampleUV);
            if (depth < best.z) {
                best = vec3(sampleUV, depth);
            }
        }
    }
    return best;
}

vec3 viewPosition(vec2 ndc, float depth) {
    vec4 far = cam.invProjection * vec4(ndc, 1.0, 1.0);
    far /= far.w;
    if (cam.projection[3][3] == 1.0) {
        return vec3(far.xy, depth);
    }
    return far.xyz * (depth / far.z);
}

// The history between its pixels, with a Catmull-Rom filter: a linear one
// blurs a little more in every frame the camera moves.
vec3 historyAt(vec2 uv) {
    vec2 size = vec2(textureSize(historyImage, 0));
    vec2 at = uv * size;
    vec2 center = floor(at - 0.5) + 0.5;
    vec2 f = at - center;
    vec2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f));
    vec2 w1 = 1.0 + f * f * (-2.5 + 1.5 * f);
    vec2 w2 = f * (0.5 + f * (2.0 - 1.5 * f));
    vec2 w3 = f * f * (-0.5 + 0.5 * f);
    vec2 w12 = w1 + w2;
    vec2 low = (center - 1.0) / size;
    vec2 middle = (center + w2 / w12) / size;
    vec2 high = (center + 2.0) / size;
    // The corners hardly count.
    vec4 sum = vec4(texture(historyImage, middle).rgb, 1.0) * w12.x * w12.y;
    sum += vec4(texture(historyImage, vec2(low.x, middle.y)).rgb, 1.0) * w0.x * w12.y;
    sum += vec4(texture(historyImage, vec2(high.x, middle.y)).rgb, 1.0) * w3.x * w12.y;
    sum += vec4(texture(historyImage, vec2(middle.x, low.y)).rgb, 1.0) * w12.x * w0.y;
    sum += vec4(texture(historyImage, vec2(middle.x, high.y)).rgb, 1.0) * w12.x * w3.y;
    return max(sum.rgb / sum.a, vec3(0.0));
}

void main() {
    vec2 texelSize = 1.0 / textureSize(currentImage, 0);
    vec3 currentColor = texture(currentImage, inUV).rgb;

    // How far that point has moved over the screen. Both cameras are taken
    // without their jitter: the history is a picture without one, and what
    // stands still has to stay on its pixel for the jitter to smooth it.
    vec3 front = nearestAround(inUV, texelSize);
    vec2 ndc = front.xy * 2.0 - 1.0 - cam.taaJitterOffset * 2.0;
    vec4 worldPos = inverse(cam.viewMatrix) *
                    vec4(viewPosition(ndc, front.z), 1.0);
    vec4 prevClip = cam.prevViewProjection * worldPos;
    vec2 prevUV = inUV + (prevClip.xy / prevClip.w - ndc) * 0.5;

    // What the pixel can look like now, from its neighbors.
    vec3 neighborMin = vec3(999.0);
    vec3 neighborMax = vec3(-999.0);

    for (int y = -1; y <= 1; y++) {
        for (int x = -1; x <= 1; x++) {
            vec2 sampleUV = inUV + vec2(x, y) * texelSize;
            vec3 sample_ycocg = RGB2YCoCg(texture(currentImage, sampleUV).rgb);
            neighborMin = min(neighborMin, sample_ycocg);
            neighborMax = max(neighborMax, sample_ycocg);
        }
    }

    vec3 history_ycocg = RGB2YCoCg(historyAt(prevUV));
    vec3 clipped_ycocg = clipAABB(neighborMin, neighborMax, history_ycocg);
    vec3 clippedHistory = YCoCg2RGB(clipped_ycocg);

    // Nothing is known about what was outside of the screen.
    float blend = BLEND_FACTOR;
    if (prevUV.x < 0.0 || prevUV.x > 1.0 || prevUV.y < 0.0 || prevUV.y > 1.0) {
        blend = 0.0;
    }

    vec3 result = mix(currentColor, clippedHistory, blend);
    outColor = vec4(result, 1.0);
}