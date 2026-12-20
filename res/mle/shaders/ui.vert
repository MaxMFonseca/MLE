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
    vec4 rect = quad.rect + vec4(-more, -more, more, more);
    if (quad.place != 0 && (quad.kind == UI_BOX || quad.kind == UI_PICTURE)) {
        // What moves with the world does not begin at a whole pixel. The pieces of a picture only grow to the outside.
        rect += vec4(equal(quad.rect, quad.shape)) * vec4(-1, -1, 1, 1);
    }
    at = mix(rect.xy, rect.zw, vec2(corner & 1, corner >> 1));
    const vec2 shift = quad.place != 0 ? pc.places.data[quad.place].pixels : vec2(0);
    gl_Position = vec4((at + shift) / pc.size * 2 - 1, 0, 1);
}
