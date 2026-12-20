#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/shaders/marks.glsl"

// Into the color of the ground, so light and shadow come later.

layout(location = 0) in vec2 flat_place;
layout(location = 1) flat in uint number;
layout(location = 0) out vec4 color;

void main() {
    const MarkData m = pc.marks.data[number];
    const float pixel = perPixel(toEdge(m, flat_place));
    // Beside an edge the depth of the pixels jumps, so the size of a pixel in the picture comes from the flat ground too.
    const vec2 dx = dFdx(flat_place) / m.size;
    const vec2 dy = dFdy(flat_place) / m.size;
    const float fill_pixel = perPixel(toFill(m, flat_place));
    const float depth = mleFetch2D(pc.ground_depth, ivec2(gl_FragCoord.xy), 0).r;
    if (depth == 0) {
        discard;
        return;
    }
    const vec2 p = inMark(m, worldPos(gl_FragCoord.xy, depth).xy);
    color = m.color;
    color.a *= clamp(0.5 - toEdge(m, p) / pixel, 0, 1) * (m.fill < 1 ? clamp(0.5 - toFill(m, p) / fill_pixel, 0, 1) : 1);
    if (m.shape == MARK_PICTURE) {
        const vec4 picture = mleTex2D(m.picture, ANISO_REPEAT, vec2(p.x, -p.y) / m.size + 0.5, vec2(dx.x, -dx.y), vec2(dy.x, -dy.y));
        color *= vec4(picture.rgb / (m.is_premultiplied != 0 ? max(picture.a, 1e-3) : 1), picture.a);
    }
}
