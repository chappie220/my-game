#version 450
#extension GL_EXT_terminate_invocation : require
#include "common/scene.glsl"
#include "common/draw.glsl"
#include "common/coverage.glsl"
#include "common/cutout.glsl"

layout(location = 0) in vec3 world;
layout(location = 1) in vec3 texCoord;
layout(set = 0, binding = 1) uniform sampler2D albedoMap;

void main() {
    cutout(texture(albedoMap, texCoord.xy).a*texCoord.z, world);
}
