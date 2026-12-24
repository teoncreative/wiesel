// The bone palette of a skinned mesh and how it moves a vertex. Define
// BONE_SET, the descriptor set of the palette, before including this.
//
// Rotations are blended as dual quaternions. A weighted sum of matrices
// would pull bent joints inwards and make them lose volume.

#define MAX_BONES 256

layout(set = BONE_SET, binding = 0, std140) uniform BoneMatrices {
    mat4 bones[MAX_BONES];
} boneData;

vec4 quatMultiply(vec4 a, vec4 b) {
    return vec4(a.w * b.xyz + b.w * a.xyz + cross(a.xyz, b.xyz), a.w * b.w - dot(a.xyz, b.xyz));
}

vec4 quatFromRotation(mat3 m) {
    float trace = m[0][0] + m[1][1] + m[2][2];
    vec4 q;
    if (trace > 0.0) {
        q = vec4(m[1][2] - m[2][1], m[2][0] - m[0][2], m[0][1] - m[1][0], 1.0 + trace);
    } else if (m[0][0] > m[1][1] && m[0][0] > m[2][2]) {
        q = vec4(1.0 + m[0][0] - m[1][1] - m[2][2], m[0][1] + m[1][0], m[0][2] + m[2][0], m[1][2] - m[2][1]);
    } else if (m[1][1] > m[2][2]) {
        q = vec4(m[0][1] + m[1][0], 1.0 + m[1][1] - m[0][0] - m[2][2], m[1][2] + m[2][1], m[2][0] - m[0][2]);
    } else {
        q = vec4(m[0][2] + m[2][0], m[1][2] + m[2][1], 1.0 + m[2][2] - m[0][0] - m[1][1], m[0][1] - m[1][0]);
    }
    return normalize(q);
}

mat3 rotationFromQuat(vec4 q) {
    vec3 d = 2.0 * q.xyz;
    vec3 x = q.x * d;
    vec3 w = q.w * d;
    float yy = q.y * d.y;
    float yz = q.y * d.z;
    float zz = q.z * d.z;
    return mat3(1.0 - yy - zz, x.y + w.z, x.z - w.y,
                x.y - w.z, 1.0 - x.x - zz, yz + w.x,
                x.z + w.y, yz - w.x, 1.0 - x.x - yy);
}

// A bone scaled to nothing has no direction of its own.
vec3 directionOr(vec3 v, vec3 otherwise) {
    float lengthSq = dot(v, v);
    return lengthSq > 1e-12 ? v * inversesqrt(lengthSq) : otherwise;
}

// The matrix that moves a vertex with the given bones. The weights must not
// all be zero.
mat4 skinMatrix(ivec4 indices, vec4 weights) {
    vec4 real = vec4(0.0);
    vec4 dual = vec4(0.0);
    // What is left of the bones without their rotation, mostly the scale.
    mat3 stretch = mat3(0.0);
    vec4 reference = vec4(0.0);
    for (int i = 0; i < 4; i++) {
        if (weights[i] <= 0.0) {
            continue;
        }
        mat4 bone = boneData.bones[indices[i]];
        vec3 x = directionOr(bone[0].xyz, vec3(1.0, 0.0, 0.0));
        vec3 side = abs(x.y) < 0.9 ? vec3(0.0, 1.0, 0.0) : vec3(0.0, 0.0, 1.0);
        vec3 y = directionOr(bone[1].xyz - x * dot(x, bone[1].xyz), normalize(side - x * dot(x, side)));
        mat3 rotation = mat3(x, y, cross(x, y));
        vec4 q = quatFromRotation(rotation);
        // A quaternion and its negative are the same turn. All take the one
        // on the side of the first.
        if (dot(reference, reference) == 0.0) {
            reference = q;
        }
        float weight = dot(q, reference) < 0.0 ? -weights[i] : weights[i];
        real += weight * q;
        dual += weight * 0.5 * quatMultiply(vec4(bone[3].xyz, 0.0), q);
        stretch += weights[i] * (transpose(rotation) * mat3(bone));
    }
    float size = length(real);
    real /= size;
    dual /= size;
    stretch /= weights.x + weights.y + weights.z + weights.w;
    mat3 turn = rotationFromQuat(real) * stretch;
    vec3 move = 2.0 * quatMultiply(dual, vec4(-real.xyz, real.w)).xyz;
    return mat4(vec4(turn[0], 0.0), vec4(turn[1], 0.0), vec4(turn[2], 0.0), vec4(move, 1.0));
}
