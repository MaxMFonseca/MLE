#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/shaders/heap.glsl"
#include "shaders/test.h"

MLE_PUSH(CornersPC, pc)
layout(location = 0) out vec4 color;

void main() {
    const Corner corner = pc.corners.data[gl_VertexIndex];
    gl_Position = vec4(corner.pos, corner.depth, 1);
    color = corner.color;
}
