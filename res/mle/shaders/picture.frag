#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/shaders/heap.glsl"
#include "mle/shaders/scene.h"

// A picture as large as the target

MLE_PUSH(PicturePC, pc)
layout(location = 0) out vec4 color;

void main() { color = mleFetch2D(pc.picture, ivec2(gl_FragCoord.xy), 0); }
