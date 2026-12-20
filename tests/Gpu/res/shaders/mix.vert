#version 460
#extension GL_GOOGLE_include_directive : require
#include "shaders/mix.glsl"

// A strip of two triangles over the rectangle
void main() {
    const uvec2 corner = uvec2(gl_VertexIndex & 1, gl_VertexIndex >> 1);
    const vec2 pixel = vec2(mix_.to[0].offset + (corner * mix_.to[0].extent));
    gl_Position = vec4((pixel / pc.size * 2) - 1, pc.depth, 1);
}
