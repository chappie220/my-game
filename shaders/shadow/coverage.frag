#version 450
#extension GL_EXT_terminate_invocation : require
#include "common/draw.glsl"
#include "common/coverage.glsl"
void main() {
    if (!covered()) terminateInvocation;
}
