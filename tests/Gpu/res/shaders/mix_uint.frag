#version 460
#extension GL_GOOGLE_include_directive : require
#include "shaders/mix.glsl"

layout(location = 0) out uvec4 out_color;

void main() { out_color = uvec4(pixelOf(newValue(uvec2(gl_FragCoord.xy)))); }
