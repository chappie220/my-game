#version 450
#include "common/scene.glsl"
#include "common/draw.glsl"

layout(location = 0) in vec3 position;

layout(location = 0) out vec3 world;
void main() {
    vec4 relative = drawData.model * vec4(position, 1);
    world = relative.xyz;
    gl_Position = scene.lightVP * relative;
}
