#version 450
layout(location = 0) out vec3 color;
const vec2 p[] = vec2[](vec2(-.65, .60), vec2(.65, .60), vec2(0, -.68));
const vec3 c[] = vec3[](vec3(.95, .18, .12), vec3(.18, .85, .46), vec3(.16, .45, .95));
void main() {
    gl_Position = vec4(p[gl_VertexIndex], 0, 1);
    color = c[gl_VertexIndex];
}
