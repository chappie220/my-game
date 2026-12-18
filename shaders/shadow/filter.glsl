layout(set = 0, binding = 2) uniform sampler2D shadowMap;

#if PCF_RADIUS == 1
// Gather returns (left bottom, right bottom, right top, left top) in UV
// coordinates. Interpolate comparison results, never the depths themselves.
float compareQuad(vec2 center, vec2 x, vec2 y, float receiver) {
    vec4 z = textureGather(shadowMap, center);
    return dot(step(vec4(receiver), z), x.xyyx * y.yyxx);
}
#endif

float biasedVisibility(vec4 lightSpace, float bias) {
    if (scene.eye.w == 0. || lightSpace.w <= .00001)
        return 1.;
    vec3 ndc = lightSpace.xyz / lightSpace.w;
    vec2 uv = ndc.xy * .5 + .5;
    if (any(lessThan(uv, vec2(0))) || any(greaterThan(uv, vec2(1))) || ndc.z <= 0 || ndc.z >= 1)
        return 1.;
    float receiver = ndc.z - bias;
#if PCF_RADIUS == 1
    // A sliding 3x3 box overlaps four columns and rows. Gather disjoint
    // 2x2 quads about exact texel boundaries, independent of UV rounding.
    vec2 size = vec2(textureSize(shadowMap, 0));
    vec2 point = uv * size - .5;
    vec2 origin = floor(point);
    vec2 f = point - origin;
    vec2 a = origin / size;
    vec2 b = (origin + 2.) / size;
    vec2 left = vec2(1. - f.x, 1.), right = vec2(1., f.x);
    vec2 top = vec2(1. - f.y, 1.), bottom = vec2(1., f.y);
    float value = (compareQuad(a, left, top, receiver)
                 + compareQuad(vec2(b.x, a.y), right, top, receiver)
                 + compareQuad(vec2(a.x, b.y), left, bottom, receiver)
                 + compareQuad(b, right, bottom, receiver)) / 9.;
#else
    float value = float(receiver <= textureLod(shadowMap, uv, 0.).r);
#endif
    float strength = scene.eye.w;
    if ((scene.sky.w < -.5 || planetary() || scene.settings.w > 0.) && scene.settings.z <= 0.) {
        // The local shadow map follows the eye. Fade its border in
        // light space before a receiver leaves the finite projection.
        float edge = max(abs(ndc.x), abs(ndc.y));
        strength *= 1. - smoothstep(.74, 1., edge);
        strength *= smoothstep(0., .05, min(ndc.z, 1.-ndc.z));
    }
    return mix(1., value, strength);
}

float visibility(vec4 lightSpace, float cosine) {
    return biasedVisibility(lightSpace,max(.00008,.0008*(1.-cosine)));
}
