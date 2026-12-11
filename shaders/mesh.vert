#version 450
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec3 albedo;
layout(location = 3) in vec2 material;
layout(location = 4) in vec2 uv;
layout(set = 0, binding = 0) uniform Camera {
    mat4 viewProjection;
    mat4 lightVP;
    vec4 eye;
    vec4 light;
} scene;
layout(location = 0) out vec3 world;
layout(location = 1) out vec3 n;
layout(location = 2) out vec3 baseColor;
layout(location = 3) out vec2 metalRough;
layout(location = 4) out vec2 texCoord;
layout(location = 5) out vec4 lightSpace;
void main() {
    world = position;
    n = normal;
    baseColor = albedo;
    metalRough = material;
    texCoord = uv;
    lightSpace = scene.lightVP * vec4(position, 1);
    gl_Position = scene.viewProjection * vec4(position, 1);
}
