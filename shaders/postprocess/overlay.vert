#version 450
#include "common/draw.glsl"

void main() {
    const vec2 positions[6] = vec2[6](vec2(0,0),vec2(1,0),vec2(1,1),
                                      vec2(0,0),vec2(1,1),vec2(0,1));
    vec2 p = drawData.baseMetal.xy + positions[gl_VertexIndex]*drawData.baseMetal.zw;
    gl_Position = vec4(p*2.-1.,0.,1.);
}
