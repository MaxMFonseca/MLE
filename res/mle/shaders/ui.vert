#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/shaders/heap.glsl"
#include "mle/shaders/ui.h"

MLE_PUSH(UiPC, pc)
layout(location = 0) out vec2 at;  // In pixels of the UI
layout(location = 1) flat out uint number;

const uint CORNERS[6] = uint[6](0, 1, 2, 2, 1, 3);

void main() {
    number = gl_VertexIndex / 6;
    const UiQuad quad = pc.quads.data[number];
    const uint corner = CORNERS[gl_VertexIndex % 6];
    const float more = quad.kind == UI_SHADOW ? quad.soft : 0;
    at = mix(quad.rect.xy - more, quad.rect.zw + more, vec2(corner & 1, corner >> 1));
    gl_Position = vec4(at / pc.size * 2 - 1, 0, 1);
}
