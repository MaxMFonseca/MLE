#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/shaders/marks.glsl"

// Over the finished picture, so nothing changes its color. A dark line and a bright one along the edge are there at every size, on every ground.

const float LINE = 2;  // Pixels, for each of the two
const float EMPTY = 0.35;  // How much is there where it has not filled yet
const float RIM = 0.8;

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
    const ivec2 at = ivec2(gl_FragCoord.xy + view.guard);
    const float depth = mleFetch2D(pc.ground_depth, at, 0).r;
    if (depth == 0 || mleFetch2D(pc.depth, at, 0).r != depth) {
        discard;  // Somebody stands there.
        return;
    }
    const vec2 p = inMark(m, worldPos(at, depth).xy);
    const float inside = -toEdge(m, p) / pixel;
    const float filled = clamp(0.5 - toFill(m, p) / fill_pixel, 0, 1);
    float shape = clamp(inside + 0.5, 0, 1) * m.color.a;
    if (m.shape == MARK_PICTURE) {
        shape *= mleTex2D(m.picture, ANISO_REPEAT, vec2(p.x, -p.y) / m.size + 0.5, vec2(dx.x, -dx.y), vec2(dy.x, -dy.y)).a * mix(EMPTY, 1, filled);
        color = vec4(m.color.rgb, 1) * shape;
        return;
    }
    const float line = clamp(2 * LINE + 0.5 - inside, 0, 1);
    const float rim = clamp(LINE + 0.5 - inside, 0, 1);
    const float alpha = shape * mix(mix(EMPTY, 1, max(filled, line)), RIM, rim);
    color = vec4(m.color.rgb * (1 - rim), 1) * alpha;
}
