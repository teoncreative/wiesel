// Matches ReflectionPushConstants.
layout(push_constant) uniform Params {
    float reach;        // in meters
    float maxRoughness; // rougher surfaces mirror only the sky
    float strength;
} params;
