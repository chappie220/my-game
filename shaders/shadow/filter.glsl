layout(set = 0, binding = 2) uniform sampler2D shadowMap;

float visibility(vec4 lightSpace, float cosine) {
    if (scene.eye.w == 0. || lightSpace.w <= .00001)
        return 1.;
    vec3 ndc = lightSpace.xyz / lightSpace.w;
    vec2 uv = ndc.xy * .5 + .5;
    if (any(lessThan(uv, vec2(0))) || any(greaterThan(uv, vec2(1))) || ndc.z <= 0 || ndc.z >= 1)
        return 1.;
    vec2 texel = 1. / vec2(textureSize(shadowMap, 0));
    float bias = max(.00008, .0008 * (1. - cosine));
    float sum = 0.;
    for (int y = -PCF_RADIUS; y <= PCF_RADIUS; ++y)
        for (int x = -PCF_RADIUS; x <= PCF_RADIUS; ++x)
            sum += float(ndc.z - bias <= textureLod(shadowMap, uv + vec2(x, y) * texel, 0.).r);
    const float width = 2. * PCF_RADIUS + 1.;
    return mix(1., sum / (width * width), scene.eye.w);
}
