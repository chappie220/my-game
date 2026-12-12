#version 450
#include "common/draw.glsl"
layout(set = 0, binding = 5, std430) readonly buffer Overlay {
    uint pixel[];
} hud;
layout(location = 0) out vec4 outColor;
void main() {
    // A raster quad can straddle a patch even when it is fully on screen.
    // Keep the read inside this patch, including on speculative lanes.
    if (gl_HelperInvocation) return;
    ivec2 p = ivec2(gl_FragCoord.xy)-ivec2(drawData.climate.xy);
    ivec2 size = ivec2(drawData.climate.z,drawData.factors.x);
    uvec2 q = uvec2(clamp(p,ivec2(0),size-1));
    uint index = drawData.climate.w+q.y*drawData.climate.z+q.x;
    vec4 s = unpackUnorm4x8(hud.pixel[index]);
    vec3 linear = mix(pow((s.rgb+.055)/1.055,vec3(2.4)),s.rgb/12.92,
                      lessThanEqual(s.rgb,vec3(.04045)));
    outColor = vec4(linear, s.a);
}
