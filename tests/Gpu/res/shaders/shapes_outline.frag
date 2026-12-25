#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/outline.glsl"
#include "shaders/shapes.glsl"

void main() {
    vec3 pos;
    vec3 normal;
    if (trace(pos, normal) == NOTHING) {
        discard;
        return;
    }
    writeOutline(pc.number, depthOf(pos));
}
