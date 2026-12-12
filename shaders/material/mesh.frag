#version 450
#ifdef OMG_TRANSITION
#extension GL_EXT_terminate_invocation : require
#endif
#include "common/scene.glsl"
#include "common/draw.glsl"
#ifdef OMG_TRANSITION
#include "common/coverage.glsl"
#endif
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

layout(location = 6) in vec2 surfaceData;

// Periodic planet-fixed detail. Filtering removes frequencies below the pixel footprint.
float hash3(ivec3 cell) {
    uvec3 q = uvec3(cell) * uvec3(1597334677u,3812015801u,2798796415u);
    uint h = (q.x ^ q.y ^ q.z) * 2246822519u;
    return float(h ^ (h >> 16)) * (1. / 4294967296.);
}
float grain(vec3 p, float frequency, float footprint) {
    float weight = 1. - smoothstep(.28, 1.2, footprint * frequency);
    if (weight <= 0.) return 0.;
    vec3 q = p*frequency;
    ivec3 base = ivec3(floor(q));
    int mask = int(65536.*frequency)-1;
    vec3 u = fract(q);
    u = u*u*(3.-2.*u);
    vec2 plane;
    for(int z=0;z<2;++z) {
        vec2 row;
        for(int y=0;y<2;++y) {
            ivec3 cell = base + ivec3(0,y,z);
            row[y] = mix(hash3(cell & mask),hash3((cell+ivec3(1,0,0)) & mask),u.x);
        }
        plane[z] = mix(row.x,row.y,u.y);
    }
    return (mix(plane.x,plane.y,u.z) - .5)*weight;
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
        : unitVector(scene.settings.w > 0. ? -world : scene.eye.xyz - world);
    vec3 L = unitVector(scene.lightDirection.xyz);
    vec3 tint = mix(vec3(1.), texture(albedoMap, texCoord).rgb, drawData.factors.z);
    vec3 albedo = clamp(drawData.baseMetal.rgb * vertexColor * tint, 0., 1.);
    if (scene.settings.w > 0. && surfaceData.y >= 0.) {
        vec3 p = world + scene.eye.xyz;
        float footprint = max(length(dFdx(world)),length(dFdy(world)));
        float detail = grain(p,16.,footprint)*.55 + grain(p,2.,footprint)*.34
                     + grain(p,.125,footprint)*.3 + grain(p,.015625,footprint)*.32
                     + grain(p,.001953125,footprint)*.22;
        albedo *= 1. + (1.-surfaceData.x)*detail;
        // Preserve a sharp land/water interface on the distant sphere.
        if(scene.sunColor.w > 100000.) {
            float ocean = smoothstep(.42,.63,surfaceData.x);
            albedo = mix(albedo,vec3(.006,.055,.14),ocean*.84);
        }
    }
    // Bilinear corner weights from the same spherical field on both sides of an edge.
    bool climate = scene.fog.w > 0.;
    float wet = 0.;
    if (climate && surfaceData.y > .99) {
        uvec4 c = drawData.climate;
        vec4 field = mix(mix(unpackUnorm4x8(c.x), unpackUnorm4x8(c.y), texCoord.x),
                         mix(unpackUnorm4x8(c.z), unpackUnorm4x8(c.w), texCoord.x), texCoord.y);
        float land = 1. - smoothstep(.08,.6,surfaceData.x);
        wet = field.x * land;
        vec3 leaves = mix(vec3(.062,.175,.038), vec3(.44,.169,.037),field.w);
        vec3 substrate = mix(vec3(.32,.215,.114),leaves,field.z);
        float relief = clamp(dot(vertexColor,vec3(.7,1.,.3))+.5,.63,1.22);
        albedo = mix(albedo,substrate*relief,land*.75)*(1.-.34*wet);
        albedo = mix(albedo,vec3(.81,.88,.96),field.y*land);
    }
    // Analytically filter window openings on reduced facade tiers. At long
    // range the footprint converges to the average glass fraction instead
    // of alternating whole rows as the camera crosses a subpixel boundary.
    float glazing = 0.;
    if (surfaceData.y < 0.) {
        bool retail = surfaceData.y == -2.;
        bool factory = surfaceData.y == -3.;
        bool balconies = surfaceData.y == -4.;
        vec2 halfPane = retail ? vec2(.435, .391) :
                        factory ? vec2(.365,.153) : vec2(.306,.31);
        vec2 bay = fract(texCoord);
        vec2 delta = abs(bay - vec2(.5, factory ? .73 : .52));
        vec2 filterWidth = max(fwidth(texCoord), vec2(.0001));
        vec2 pane = 1. - smoothstep(halfPane - filterWidth*.48, halfPane + filterWidth*.48, delta);
        pane = mix(pane, 2.*halfPane, smoothstep(vec2(.45),vec2(1.),filterWidth));
        glazing = pane.x * pane.y * step(0.,texCoord.y);
        float resolved = 1. - smoothstep(.32, 1., max(filterWidth.x,filterWidth.y));
        float room = hash3(ivec3(floor(texCoord), surfaceData.x*255.));
        vec3 tint = mix(vec3(.053,.111,.16),vec3(.102,.19,.255),surfaceData.x);
        tint *= 1.+(room-.5)*.72*resolved;
        float band = 1. - smoothstep(.03, .065+filterWidth.y*.1, min(bay.y,1.-bay.y));
        albedo *= 1.-.24*band*resolved;
        albedo = mix(albedo,tint,glazing);
        if (balconies) albedo = mix(albedo, vec3(.82,.77,.67), band*.85*resolved);
        if (texCoord.y<0.) albedo = vec3(.21,.19,.17);
    }
    float metal = clamp(drawData.baseMetal.w, 0., 1.);
    Surface s = Surface(albedo, mix(vec3(.04), albedo, metal), metal, clamp(drawData.emissiveRough.w, .05, 1.));
    if (surfaceData.y < 0.) s.rough = mix(.69,.225,glazing);
    else if (scene.settings.w > 0.)
        s.rough = mix(s.rough, .24, max(wet,surfaceData.x));
    vec3 sun = scene.sunColor.rgb * scene.lightDirection.w;
    vec3 direct = sun * scatter(s, N, V, L) * visibility(lightSpace, max(dot(geom, L), 0.));
    int count = clamp(int(scene.settings.y), 0, 16);
    for (int i = 0; i < count; ++i)
        direct += localContribution(scene.lights[i], s, N, V);
    vec3 hdr = direct + environment(s, N, V) * drawData.factors.x + drawData.emissiveRough.rgb;
    if (climate) {
        hdr = mix(hdr,scene.fog.rgb,1.-exp(-length(world)*scene.fog.w));
    }
    if (drawData.factors.w > 0.) {
        vec2 edge = min(texCoord, 1. - texCoord) / max(fwidth(texCoord), vec2(1.e-6));
        vec3 levelColor = .55 + .43*cos(drawData.factors.w*1.47 + vec3(0., 2., 4.));
        hdr = mix(vec3(.02), levelColor * (.42+.65*max(0.,dot(geom,L))),
                  smoothstep(.25,1.2,min(edge.x,edge.y)));
    }
#ifdef OMG_TRANSITION
    if (!covered(world)) terminateInvocation;
#endif
    outColor = vec4(clamp(hdr, 0., 65504.), 1.);
}
