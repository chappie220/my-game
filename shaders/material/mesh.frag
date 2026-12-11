#version 450
#include "common/scene.glsl"
#include "common/draw.glsl"
#include "lighting/brdf.glsl"
#include "shadow/filter.glsl"

layout(location = 0) in vec3 world;
layout(location = 1) in vec3 n;
layout(location = 2) in vec3 vertexColor;
layout(location = 3) in vec4 t;
layout(location = 4) in vec2 texCoord;
layout(location = 5) in vec4 lightSpace;

layout(set = 0, binding = 1) uniform sampler2D albedoMap;
layout(set = 0, binding = 3) uniform sampler2D normalMap;
layout(location = 0) out vec4 outColor;

vec3 localContribution(LocalLight lamp, Surface s, vec3 N, vec3 V) {
    vec3 offset = lamp.positionRange.xyz - world;
    float d2 = dot(offset, offset), radius = lamp.positionRange.w;
    if (d2 >= radius * radius)
        return vec3(0.);
    vec3 L = unitVector(offset);
    float fade = 1. - d2 / (radius * radius);
    float attenuation = fade * fade / max(d2, .01);
    float outer = lamp.directionOuter.w;
    if (outer >= -1.) {
        float cone = dot(-L, unitVector(lamp.directionOuter.xyz));
        attenuation *= smoothstep(outer, max(outer + .0001, lamp.params.x), cone);
    }
    return lamp.colorIntensity.rgb * (lamp.colorIntensity.w * attenuation) * scatter(s, N, V, L);
}

void main() {
    vec3 geom = unitVector(n);
    vec3 T = unitVector(t.xyz - geom * dot(t.xyz, geom));
    vec3 B = cross(geom, T) * sign(t.w);
    vec3 mapped = texture(normalMap, texCoord).xyz * 2. - 1.;
    vec3 N = unitVector(geom * max(mapped.z, .001) + (T * mapped.x + B * mapped.y) * drawData.factors.y);
    // The depth row of the RH_ZO orthographic matrix points away from the eye.
    vec3 V = scene.settings.z > .5
        ? -unitVector(vec3(scene.viewProjection[0].z, scene.viewProjection[1].z, scene.viewProjection[2].z))
        : unitVector(scene.eye.xyz - world);
    vec3 L = unitVector(scene.lightDirection.xyz);
    vec3 tint = mix(vec3(1.), texture(albedoMap, texCoord).rgb, drawData.factors.z);
    vec3 albedo = clamp(drawData.baseMetal.rgb * vertexColor * tint, 0., 1.);
    float metal = clamp(drawData.baseMetal.w, 0., 1.);
    Surface s = Surface(albedo, mix(vec3(.04), albedo, metal), metal, clamp(drawData.emissiveRough.w, .05, 1.));
    vec3 sun = scene.sunColor.rgb * scene.lightDirection.w;
    vec3 direct = sun * scatter(s, N, V, L) * visibility(lightSpace, max(dot(geom, L), 0.));
    int count = clamp(int(scene.settings.y), 0, 16);
    for (int i = 0; i < count; ++i)
        direct += localContribution(scene.lights[i], s, N, V);
    vec3 hdr = direct + environment(s, N, V) * drawData.factors.x + drawData.emissiveRough.rgb;
    outColor = vec4(clamp(hdr, 0., 65504.), 1.);
}
