// Each pixel belongs to one half-open interval in both color and shadow.
// A replacement survey and the planetary ground share the same radial ramp.
float surveyWeight(vec3 position) {
    float r = length(position - scene.blendSphere.xyz) / scene.blendSphere.w;
    return 1. - smoothstep(.8, 1., r);
}
bool covered(vec3 position) {
    uint limits = uint(-drawData.factors.w);
    float order = fract(52.982 * fract(dot(floor(gl_FragCoord.xy),
                                           vec2(.06711056, .00583715))));
    float index = order * 2047.;
    float low = float((limits >> 11u) & 2047u), high = float(limits & 2047u);
    uint region = limits >> 22u;
    if (region != 0u) {
        float weight = surveyWeight(position);
        low *= weight;
        if (region == 1u) high *= weight;
    }
    return index >= low && index < high;
}
