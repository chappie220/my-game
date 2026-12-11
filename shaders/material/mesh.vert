#version 450
#include "common/scene.glsl"
#include "common/draw.glsl"

layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec3 albedo;
layout(location = 3) in vec2 legacyMetalRough;
layout(location = 4) in vec2 uv;
layout(location = 5) in vec4 tangent;

layout(location = 0) out vec3 world;
layout(location = 1) out vec3 n;
layout(location = 2) out vec3 vertexColor;
layout(location = 3) out vec4 t;
layout(location = 4) out vec2 texCoord;
layout(location = 5) out vec4 lightSpace;

layout(location = 6) out vec2 surfaceData;

void main() {
    vec4 relative = drawData.model * vec4(position, 1);
    mat3 basis = mat3(drawData.model);
    world = relative.xyz;
    n = transpose(inverse(basis)) * normal;
    t = vec4(basis * tangent.xyz, tangent.w * sign(determinant(basis)));
    vertexColor = albedo;
    surfaceData = legacyMetalRough;
    texCoord = uv;
    lightSpace = scene.lightVP * relative;
    gl_Position = scene.viewProjection * relative;
    // Infinite far plane with reversed D32 for planetary camera ranges.
    if (scene.settings.w > 0.) gl_Position.z = scene.settings.w;
}
