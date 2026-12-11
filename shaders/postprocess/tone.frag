#version 450
#include "common/scene.glsl"

layout(set = 0, binding = 4) uniform sampler2D hdrImage;
layout(location = 0) out vec4 outColor;

void main() {
    vec3 hdr = texelFetch(hdrImage, ivec2(gl_FragCoord.xy), 0).rgb * scene.settings.x;
    outColor = vec4(hdr / (1. + hdr), 1.);
}
