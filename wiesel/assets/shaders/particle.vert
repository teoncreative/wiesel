#version 450
#extension GL_GOOGLE_include_directive : require

#include "view_direction.glsl"

// Billboard particles. No vertex buffer: six vertices per particle, expanded
// from the instance list by gl_VertexIndex.

struct ParticleInstance {
    vec4 positionSize;     // xyz world position, w size
    vec4 color;
    vec4 velocityRotation; // xyz world velocity, w rotation in radians
    vec4 uvRect;           // xy offset, zw scale
};

layout(set = 0, binding = 0, std430) readonly buffer Instances {
    ParticleInstance instances[];
};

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
    vec4 ambient;
} cam;

#include "particle_push.glsl"
#include "color_space.glsl"

layout(location = 0) out vec2 outUV;
layout(location = 1) out vec4 outColor;
layout(location = 2) out float outViewDepth;

const uint kModeStretched = 1u;
const uint kModeHorizontal = 2u;
const uint kModeVertical = 3u;

const vec2 kCorners[6] = vec2[6](
    vec2(-0.5, -0.5),
    vec2( 0.5, -0.5),
    vec2( 0.5,  0.5),
    vec2( 0.5,  0.5),
    vec2(-0.5,  0.5),
    vec2(-0.5, -0.5)
);

void main() {
    ParticleInstance p = instances[pc.firstElement + uint(gl_VertexIndex) / 6u];
    vec2 corner = kCorners[gl_VertexIndex % 6];

    vec3 center = p.positionSize.xyz;
    float size = p.positionSize.w;

    vec3 camRight = vec3(cam.viewMatrix[0][0], cam.viewMatrix[1][0], cam.viewMatrix[2][0]);
    vec3 camUp = vec3(cam.viewMatrix[0][1], cam.viewMatrix[1][1], cam.viewMatrix[2][1]);

    vec3 axisX;
    vec3 axisY;
    vec2 local = corner;
    if (pc.renderMode == kModeStretched) {
        vec3 velocity = p.velocityRotation.xyz;
        float speed = length(velocity);
        vec3 along = speed > 1e-5 ? velocity / speed : camUp;
        vec3 side = cross(along, viewDirection(cam.viewMatrix, cam.projection, cam.position, center));
        float sideLength = length(side);
        side = sideLength > 1e-5 ? side / sideLength : camRight;
        float stretched = size * pc.lengthScale + speed * pc.speedScale;
        axisX = side * size;
        axisY = along * stretched;
        // Keep the leading edge where an unstretched particle would have it.
        center -= along * (stretched - size) * 0.5;
    } else {
        float c = cos(p.velocityRotation.w);
        float s = sin(p.velocityRotation.w);
        local = vec2(corner.x * c - corner.y * s, corner.x * s + corner.y * c);
        if (pc.renderMode == kModeHorizontal) {
            axisX = vec3(size, 0.0, 0.0);
            axisY = vec3(0.0, 0.0, size);
        } else if (pc.renderMode == kModeVertical) {
            vec3 flatRight = vec3(camRight.x, 0.0, camRight.z);
            float flatLength = length(flatRight);
            flatRight = flatLength > 1e-5 ? flatRight / flatLength : vec3(1.0, 0.0, 0.0);
            axisX = flatRight * size;
            axisY = vec3(0.0, size, 0.0);
        } else {
            axisX = camRight * size;
            axisY = camUp * size;
        }
    }

    vec3 world = center + axisX * local.x + axisY * local.y;
    vec4 viewPos = cam.viewMatrix * vec4(world, 1.0);
    gl_Position = cam.projection * viewPos;

    vec2 unit = vec2(corner.x + 0.5, 0.5 - corner.y);
    outUV = p.uvRect.xy + unit * p.uvRect.zw;
    outColor = vec4(toLinear(p.color.rgb), p.color.a);
    outViewDepth = abs(viewPos.z);
}
