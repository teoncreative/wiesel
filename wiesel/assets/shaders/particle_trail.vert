#version 450
#extension GL_GOOGLE_include_directive : require

// Particle trail ribbons. The CPU builds the ribbon facing the camera and
// writes finished triangles; this only pulls them out of the buffer.

struct TrailVertex {
    vec4 position; // xyz world position
    vec4 color;
    vec4 uv;       // xy
};

layout(set = 0, binding = 0, std430) readonly buffer Vertices {
    TrailVertex vertices[];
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

void main() {
    TrailVertex v = vertices[pc.firstElement + uint(gl_VertexIndex)];
    vec4 viewPos = cam.viewMatrix * vec4(v.position.xyz, 1.0);
    gl_Position = cam.projection * viewPos;
    outUV = v.uv.xy;
    outColor = vec4(toLinear(v.color.rgb), v.color.a);
    outViewDepth = abs(viewPos.z);
}
