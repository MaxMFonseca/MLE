#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/shaders/heap.glsl"
#include "shaders/models.h"

MLE_PUSH(DrawModelPC, pc)
layout(location = 0) out vec4 color;

void main() {
    gl_Position = pc.to_screen * vec4(pc.positions.data[gl_VertexIndex], 1);
    color = unpackUnorm4x8(pc.attributes.data[gl_VertexIndex].color);
}
