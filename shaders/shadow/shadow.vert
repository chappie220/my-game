#version 450
#include "common/scene.glsl"
#include "common/draw.glsl"

layout(location = 0) in vec3 position;
layout(location = 6) in vec4 instance0;
layout(location = 7) in vec4 instance1;
layout(location = 8) in vec4 instance2;
layout(location = 9) in vec4 instance3;

layout(location = 0) out vec3 world;
#ifdef OMG_ALPHA_CUTOUT
layout(location = 4) in vec2 uv;
layout(location = 1) out vec2 texCoord;
#endif
void main() {
#ifdef OMG_ALPHA_CUTOUT
    texCoord = uv;
#endif
    mat4 model = gl_InstanceIndex == 0 ? drawData.model : drawData.model * mat4(instance0, instance1, instance2, instance3);
    vec4 relative = model * vec4(position, 1);
    world = relative.xyz;
    gl_Position = scene.lightVP * relative;
}
