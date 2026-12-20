#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/gbuffer.glsl"
#include "shaders/shapes.glsl"

void main() {
    vec3 pos;
    vec3 normal;
    if (trace(pos, normal) == NOTHING) {
        discard;
        return;
    }
    gl_FragDepth = depthOf(pos);
}
