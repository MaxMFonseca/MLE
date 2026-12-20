#version 460
#extension GL_GOOGLE_include_directive : require
#include "shaders/mix.glsl"

void main() { gl_FragDepth = uintBitsToFloat(pixelOf(newValue(uvec2(gl_FragCoord.xy)))); }
