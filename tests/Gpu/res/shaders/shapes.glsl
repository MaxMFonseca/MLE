#include "shaders/shapes.h"

MLE_PUSH(ShapesPC, pc)

const uint NOTHING = 0xFFFFFFFF;

// The first shape that is seen through this pixel. Works for cameras and for the parallel light of a sun.
uint trace(out vec3 pos, out vec3 normal) {
    const vec2 place = gl_FragCoord.xy / view.size * 2 - 1;
    const vec4 near = view.view_proj_inv * vec4(place, 1, 1);
    const vec4 behind = view.view_proj_inv * vec4(place, 0.5, 1);
    const vec3 from = near.xyz / near.w;
    const vec3 ray = normalize(behind.xyz / behind.w - from);
    uint ret = NOTHING;
    float first = 1e9;
    for (uint i = 0; i < pc.count; ++i) {
        const Shape shape = pc.shapes.data[i];
        const vec3 a = transpose(shape.axes) * (from - shape.center);
        const vec3 b = transpose(shape.axes) * ray;
        vec2 hits;  // Distances of the front and the back
        vec3 n;
        if (shape.ball != 0) {
            const vec3 p = a / shape.size;
            const vec3 d = b / shape.size;
            const float half_way = -dot(p, d) / dot(d, d);
            const vec3 closest = p + half_way * d;
            const float left = 1 - dot(closest, closest);
            if (left < 0) {
                continue;
            }
            hits = half_way + vec2(-1, 1) * sqrt(left / dot(d, d));
            n = (p + hits.x * d) / shape.size;
        } else {
            const vec3 d = mix(b, vec3(1e-12), equal(b, vec3(0)));
            const vec3 front = (-sign(d) * shape.size - a) / d;
            const vec3 back = (sign(d) * shape.size - a) / d;
            hits = vec2(max(front.x, max(front.y, front.z)), min(back.x, min(back.y, back.z)));
            n = -sign(d) * vec3(equal(front, vec3(hits.x)));
        }
        if (hits.x < hits.y && hits.y > 0 && hits.x < first) {
            first = hits.x;
            ret = i;
            pos = from + ray * max(first, 0);
            normal = normalize(shape.axes * n);
        }
    }
    return ret;
}

float depthOf(vec3 pos) {
    const vec4 p = view.view_proj * vec4(pos, 1);
    return p.z / p.w;
}
