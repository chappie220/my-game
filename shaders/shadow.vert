#version 450
layout(location = 0) in vec3 position;
layout(set = 0, binding = 0) uniform Camera {
    mat4 viewProjection;
    mat4 lightVP;
    vec4 eye;
    vec4 light;
} scene;
void main() { gl_Position = scene.lightVP * vec4(position, 1); }
