#version 450
#include "common/draw.glsl"
layout(set = 0, binding = 5, std430) readonly buffer Overlay {
    uint pixel[];
} hud;
layout(location = 0) out vec4 outColor;
void main() {
    uvec2 q = uvec2(gl_FragCoord.xy)-drawData.climate.xy;
    uint index = drawData.climate.w+q.y*drawData.climate.z+q.x;
    vec4 s = unpackUnorm4x8(hud.pixel[index]);
    vec3 linear = mix(pow((s.rgb+.055)/1.055,vec3(2.4)),s.rgb/12.92,
                      lessThanEqual(s.rgb,vec3(.04045)));
    outColor = vec4(linear, s.a);
}
