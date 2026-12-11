#version 450
layout(location = 0) in vec3 world;
layout(location = 1) in vec3 n;
layout(location = 2) in vec3 baseColor;
layout(location = 3) in vec2 metalRough;
layout(location = 4) in vec2 texCoord;
layout(location = 5) in vec4 lightSpace;
layout(set = 0, binding = 0) uniform Camera {
    mat4 viewProjection;
    mat4 lightVP;
    vec4 eye;
    vec4 light;
} scene;
layout(set = 0, binding = 1) uniform sampler2D albedoMap;
layout(set = 0, binding = 2) uniform sampler2D shadowMap;
layout(location = 0) out vec4 outColor;
const float pi = 3.14159265;

float visibility(float nDotL) {
    if (scene.eye.w == 0.)
        return 1.;
    vec3 ndc = lightSpace.xyz / lightSpace.w;
    vec2 uv = ndc.xy * .5 + .5;
    if (any(lessThan(uv, vec2(0))) || any(greaterThan(uv, vec2(1))) || ndc.z <= 0 || ndc.z >= 1)
        return 1.;
    vec2 texel = 1. / vec2(textureSize(shadowMap, 0));
    float bias = max(.00008, .0008 * (1. - nDotL));
    float sum = 0.;
    for (int y = -1; y <= 1; y++)
        for (int x = -1; x <= 1; x++)
            sum += float(ndc.z - bias <= texture(shadowMap, uv + vec2(x, y) * texel).r);
    return sum / 9.;
}
float masking(float nDotV, float k) { return nDotV / (nDotV * (1. - k) + k); }
void main() {
    vec3 N = normalize(n), V = normalize(scene.eye.xyz - world), L = scene.light.xyz,
         H = normalize(V + L);
    float nl = max(dot(N, L), 0.), nv = max(dot(N, V), .0001), nh = max(dot(N, H), 0.),
          vh = max(dot(V, H), 0.);
    float metal = metalRough.x, rough = metalRough.y;
    vec3 albedo = baseColor * texture(albedoMap, texCoord).rgb;
    vec3 f0 = mix(vec3(.04), albedo, metal);
    vec3 F = f0 + (1. - f0) * pow(1. - vh, 5.);
    float a2 = pow(rough, 4.);
    float d = nh * nh * (a2 - 1.) + 1.;
    float D = a2 / (pi * d * d), k = (rough + 1.) * (rough + 1.) / 8.;
    float G = masking(nl, k) * masking(nv, k);
    vec3 spec = D * G * F / max(4. * nv * nl, .0001);
    vec3 diffuse = (1. - F) * (1. - metal) * albedo / pi;
    vec3 direct = (diffuse + spec) * vec3(5.4, 4.9, 4.3) * nl * visibility(nl);
    vec3 ambient = albedo * mix(vec3(.035, .042, .05), vec3(.21, .28, .34), N.y * .5 + .5);
    vec3 hdr = ambient + direct;
    outColor = vec4(hdr / (1. + hdr), 1.);
}
