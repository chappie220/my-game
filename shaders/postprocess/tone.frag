#version 450
#include "common/scene.glsl"
#include "common/film.glsl"
#define OMG_SKY_PASS
#include "lighting/atmosphere.glsl"

layout(set = 0, binding = 4) uniform sampler2D hdrImage;
layout(location = 0) out vec4 outColor;

void main() {
    vec4 pixel = texelFetch(hdrImage, ivec2(gl_FragCoord.xy), 0);
    vec3 hdr = pixel.rgb;
    // Standalone metro supplies a local fog column without a planet.
    if (planetary() || (scene.fog.w > 0. && pixel.a < .5)) {
        vec2 ndc = 2. * gl_FragCoord.xy / vec2(textureSize(hdrImage,0)) - 1.;
        // Flight uses a camera-relative, reverse-Z projection. The opaque
        // HDR alpha records range in km, with zero reserved for empty rays.
        vec3 ray = normalize((inverse(scene.viewProjection)*vec4(ndc, .5, 1.)).xyz);
        if (planetary()) {
            if (scene.weatherSurface.w < 0.) {
                // Negative clearance denotes a submerged planet camera.
                // Reverse-Z stores camera range in kilometres in HDR alpha.
                float depth = -scene.weatherSurface.w;
                float up = dot(scene.sky.xyz,ray);
                float path = pixel.a > 0. ? pixel.a * 1000. : 1.e5;
                float daylight = smoothstep(-.12,.45,dot(scene.sky.xyz,scene.lightDirection.xyz));
                vec3 scatter = mix(vec3(.002,.048,.072),vec3(.085,.36,.42),smoothstep(-.55,1.,up));
                vec3 transmittance = exp(-vec3(.42,.149,.115)*path);
                hdr = mix(scatter * (.12+daylight),hdr,transmittance) * exp(-.065*depth);
            } else hdr = atmosphericView(ray,hdr,pixel.a);
        } else {
            float elevation = max(0.,dot(ray, scene.sky.xyz));
            float optical = exp(-elevation * (5. - 3.*scene.sky.w));
            float alignment = max(0.,dot(ray, scene.lightDirection.xyz));
            vec3 zenith = hdr * vec3(.28,.49,.86);
            vec3 horizon = mix(hdr,vec3(dot(hdr,vec3(.23,.67,.10))),.63) * 1.75;
            hdr = mix(zenith,horizon,optical);
            hdr += scene.sunColor.rgb * scene.lightDirection.w * exp(-scene.sunColor.w/24000.)
                 * (.18*pow(alignment,32.)+3.*smoothstep(.99995,.99999,alignment));
        }
    }
    outColor = vec4(film(hdr), 1.);
}
