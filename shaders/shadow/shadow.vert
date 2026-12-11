#version 450
#include "common/scene.glsl"
#include "common/draw.glsl"

layout(location = 0) in vec3 position;

void main() {
    gl_Position = scene.lightVP * (drawData.model * vec4(position, 1));
}
