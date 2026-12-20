#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/shaders/heap.glsl"

layout(location = 0) in vec4 color;
layout(location = 0) out vec4 out_color;

void main() { out_color = mleTex2D(uint(color.z + 0.5), uint(color.w + 0.5), color.xy); }
