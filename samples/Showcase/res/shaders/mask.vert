#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/shaders/heap.glsl"
#include "shaders/mask.h"

// Something that gets an outline, for the mask of Finish::outline()

MLE_PUSH(MaskPC, pc)

void main() { gl_Position = pc.to_picture * vec4(pc.positions.data[gl_VertexIndex], 1); }
