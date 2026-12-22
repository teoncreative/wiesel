// What one draw of particles or of a ribbon is given. Matches
// ParticlePushConstant.
layout(push_constant) uniform PushData {
    uint firstElement;
    uint renderMode;
    float lengthScale;
    float speedScale;
    float additive;
    float premultiplied;
    float softDistance;
    // Share of the color that goes to bloom in its selective mode.
    float glow;
} pc;
