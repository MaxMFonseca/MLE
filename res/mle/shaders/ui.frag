#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/shaders/color.glsl"
#include "mle/shaders/heap.glsl"
#include "mle/shaders/ui.h"

MLE_PUSH(UiPC, pc)
layout(location = 0) in vec2 at;
layout(location = 1) flat in uint number;
layout(location = 0) out vec4 color;  // Linear, and multiplied with its alpha

const float TURN = 6.2831853;

vec4 toLight(vec4 srgb) { return vec4(fromSrgb(srgb.rgb) * srgb.a, srgb.a); }
vec4 toLight(uint srgb) { return toLight(unpackUnorm4x8(srgb)); }

// From here to the edge of a box, above 0 in it: https://iquilezles.org/articles/distfunctions2d
float depthIn(vec4 box, float radius) {
    const vec2 half_size = (box.zw - box.xy) * 0.5;
    const float r = min(radius, min(half_size.x, half_size.y));
    const vec2 q = abs(at - box.xy - half_size) - half_size + r;
    return r - length(max(q, 0)) - min(max(q.x, q.y), 0);
}
// How much of a pixel is on this side of an edge
float covered(float depth) { return clamp(depth + 0.5, 0, 1); }

float distanceToRay(vec2 p, vec2 dir) { return dot(p, dir) > 0 ? abs(p.x * dir.y - p.y * dir.x) : length(p); }
float filledPart(UiQuad quad) {
    if (quad.filled >= 1 || quad.filled <= 0) {
        return clamp(quad.filled, 0, 1);
    }
    const vec4 box = quad.shape;
    const vec2 to = (box.zw - box.xy) * quad.filled;
    switch (quad.filled_from) {
        case 0: return covered(box.x + to.x - at.x);
        case 1: return covered(at.x - box.z + to.x);
        case 2: return covered(box.y + to.y - at.y);
        case 3: return covered(at.y - box.w + to.y);
    }
    const vec2 p = at - (box.xy + box.zw) * 0.5;
    const float end = quad.filled * TURN;
    const float angle = atan(-p.x, p.y) + TURN * 0.5;  // With the clock, 0 at the top
    const float edge = min(distanceToRay(p, vec2(0, -1)), distanceToRay(p, vec2(sin(end), -cos(end))));
    return covered(angle < end ? edge : -edge);
}

float distanceToPiece(vec2 p, vec2 a, vec2 b) {
    const vec2 way = b - a;
    return length(p - a - way * clamp(dot(p - a, way) / max(dot(way, way), 1e-6), 0, 1));
}
float distanceToLine(UiQuad quad) {
    const vec2 a = quad.uv.xy;
    const vec2 b = quad.uv.zw;
    if (quad.filled_from <= 1) {
        return distanceToPiece(at, a, b);
    }
    const vec2 c = uintBitsToFloat(quad.colors.xy);
    const vec2 d = uintBitsToFloat(quad.colors.zw);
    float near = 1e9;
    vec2 last = a;
    for (uint i = 1; i <= quad.filled_from; ++i) {
        const float t = float(i) / quad.filled_from;
        const vec2 ab = mix(a, b, t);
        const vec2 bc = mix(b, c, t);
        const vec2 cd = mix(c, d, t);
        const vec2 next = mix(mix(ab, bc, t), mix(bc, cd, t), t);
        near = min(near, distanceToPiece(at, last, next));
        last = next;
    }
    return near;
}

void main() {
    const UiQuad quad = pc.quads.data[number];
    const vec2 uv = mix(quad.uv.xy, quad.uv.zw, (at - quad.rect.xy) / (quad.rect.zw - quad.rect.xy));
    const vec2 dx = dFdx(uv);
    const vec2 dy = dFdy(uv);
    const float depth = depthIn(quad.shape, quad.radius);
    if (quad.kind == UI_LETTER) {
        const float inside = (mleTex2D(pc.letters, LINEAR_CLAMP, uv, 0.0).r * 255 - 128) / UI_FIELD_STEPS * quad.soft;
        color = toLight(quad.colors.x) * covered(inside + quad.border);
    } else if (quad.kind == UI_LINE) {
        color = toLight(quad.border_color) * covered(quad.soft * 0.5 - distanceToLine(quad));
    } else if (quad.kind == UI_SHADOW) {
        const float near = clamp(1 + depth / quad.soft, 0, 1);
        color = toLight(quad.colors.x) * near * near * (1 - covered(depth));
    } else {
        vec4 fill;
        if (quad.kind == UI_PICTURE) {
            fill = mleTex2D(quad.picture, LINEAR_CLAMP, clamp(uv, min(quad.uv.xy, quad.uv.zw), max(quad.uv.xy, quad.uv.zw)), dx, dy) * toLight(quad.colors.x);
        } else {
            const vec2 part = clamp((at - quad.shape.xy) / (quad.shape.zw - quad.shape.xy), 0, 1);
            const vec4 top = mix(unpackUnorm4x8(quad.colors.x), unpackUnorm4x8(quad.colors.y), part.x);
            const vec4 bottom = mix(unpackUnorm4x8(quad.colors.z), unpackUnorm4x8(quad.colors.w), part.x);
            fill = toLight(mix(top, bottom, part.y));
        }
        const vec4 line = toLight(quad.border_color) * (quad.border > 0 ? 1 - covered(depth - quad.border) : 0);
        color = (fill * filledPart(quad) * (1 - line.a) + line) * covered(depth);
    }
    color *= quad.opacity;
    if (quad.clip != 0) {
        const UiClip clip = pc.clips.data[quad.clip];
        color *= covered(depthIn(clip.shape, clip.radius)) * covered(depthIn(clip.seen, 0));
    }
}
