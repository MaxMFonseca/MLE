#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/shaders/finish.h"
#include "mle/shaders/heap.glsl"

MLE_PUSH(OutlinePC, pc)
layout(location = 0) out vec4 color;

uint maskAt(ivec2 pixel) { return uint(mleFetch2D(pc.mask, pixel, 0).r * 255 + 0.5); }
float shareOf(vec2 way) { return clamp(pc.width + 1 - length(way), 0, 1); }

void main() {
    const ivec2 pixel = ivec2(gl_FragCoord.xy) + pc.corner;
    const uint mask = maskAt(pixel);
    const uint own = mask & OUTLINE_NUMBERS;
    // Higher numbers lie on lower ones, and of the same number the closest pixel counts.
    uint number = own;
    float covered = 0;
    for (int y = -pc.reach; y <= pc.reach; ++y) {
        const uvec2 near = uvec2(mleFetch2D(pc.near, pixel + ivec2(0, y), 0).rg * 255 + 0.5);
        const float share = shareOf(vec2(near.g, y));
        if (share > 0 && (near.r > number || (near.r == number && near.r != own && share > covered))) {
            number = near.r;
            covered = share;
        } else if (share == 0 && near.r > number) {
            // The highest one of this row is too far away, and hides whether there is a lower one that is closer.
            for (int x = -pc.reach; x <= pc.reach; ++x) {
                const uint other = maskAt(pixel + ivec2(x, y)) & OUTLINE_NUMBERS;
                const float closer = shareOf(vec2(x, y));
                if (closer > 0 && other != own && other <= pc.count && (other > number || (other == number && closer > covered)) &&
                    pc.outlines.data[other - 1].line.a > 0) {
                    number = other;
                    covered = closer;
                }
            }
        }
    }
    color = vec4(0);
    if ((mask & OUTLINE_HIDDEN) != 0 && own != 0 && own <= pc.count) {
        color = pc.outlines.data[own - 1].hidden;
        color.rgb *= color.a;
    }
    if (number != own) {
        const vec4 line = pc.outlines.data[number - 1].line;
        color = mix(color, vec4(line.rgb, 1), line.a * covered);
    }
    if (color.a == 0) {
        discard;
        return;
    }
}
