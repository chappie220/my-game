#version 450
#include "common/scene.glsl"

layout(set = 0, binding = 4) uniform sampler2D hdrImage;
layout(location = 0) out vec4 outColor;

void main() {
    vec4 pixel = texelFetch(hdrImage, ivec2(gl_FragCoord.xy), 0);
    vec3 hdr = pixel.rgb;
    if (scene.fog.w > 0. && pixel.a < .5 && scene.sunColor.w < 200000.) {
        vec2 ndc = 2. * gl_FragCoord.xy / vec2(textureSize(hdrImage,0)) - 1.;
        vec3 ray = normalize((inverse(scene.viewProjection)*vec4(ndc, .5, 1.)).xyz);
        float elevation = max(0.,dot(ray, scene.sky.xyz));
        float optical = exp(-elevation * (5. - 3.*scene.sky.w));
        float alignment = max(0.,dot(ray, scene.lightDirection.xyz));
        vec3 zenith = hdr * vec3(.28,.49,.86);
        vec3 horizon = mix(hdr,vec3(dot(hdr,vec3(.23,.67,.10))),.63) * 1.75;
        hdr = mix(zenith,horizon,optical);
        hdr += scene.sunColor.rgb * scene.lightDirection.w * exp(-scene.sunColor.w/24000.)
             * (.18*pow(alignment,32.)+3.*smoothstep(.99995,.99999,alignment));
    }
    hdr *= scene.settings.x;
    outColor = vec4(hdr / (1. + hdr), 1.);
}
