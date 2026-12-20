#version 460
#extension GL_GOOGLE_include_directive : require

#include "shaders/noise.glsl"

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 color;

void main() {
    color = vec4(noise(uv));
}
