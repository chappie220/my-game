#version 450
#extension GL_EXT_terminate_invocation : require
#include "common/scene.glsl"
#include "common/draw.glsl"
#include "common/coverage.glsl"
layout(location = 0) in vec3 world;
void main() {
    if (!covered(world)) terminateInvocation;
}
