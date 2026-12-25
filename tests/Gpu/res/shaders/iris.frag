#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/shaders/heap.glsl"
#include "shaders/iris.h"

// Black around a circle that gets smaller, like at the end of an old film

MLE_PUSH(IrisPC, pc)
layout(location = 0) out vec4 color;

void main() { color = vec4(0, 0, 0, clamp(distance(gl_FragCoord.xy, pc.center) - pc.radius, 0, 1)); }
