#ifndef MLE_MARKS_GLSL
#define MLE_MARKS_GLSL

#include "mle/gbuffer.glsl"
#include "mle/shaders/marks.h"

MLE_PUSH(MarksPC, pc)

// Where a place is from the middle of a mark: x is to its right, y to its front
vec2 inMark(MarkData m, vec2 pos) {
    const vec2 d = pos - m.pos;
    return vec2(dot(d, vec2(m.front.y, -m.front.x)), dot(d, m.front));
}

// Meters to the edge. Inside it is below 0.
float toEdge(MarkData m, vec2 p) {
    if (m.shape == MARK_BOX || m.shape == MARK_PICTURE) {
        const vec2 d = abs(p) - m.size * 0.5;
        return max(d.x, d.y);
    }
    const float far = length(p);
    float ret = far - m.size.x;
    if (m.shape != MARK_CIRCLE) {
        ret = max(ret, m.size.y > 0 ? m.size.y - far : ret);
    }
    if (m.shape == MARK_SECTOR && m.edge.y > -0.9999) {  // Otherwise it goes all around.
        ret = max(ret, abs(p.x) * m.edge.y - p.y * m.edge.x);
    }
    return ret;
}

// How far it still has to fill, in meters. Below 0 that has been done.
float toFill(MarkData m, vec2 p) {
    if (m.shape == MARK_BOX || m.shape == MARK_PICTURE) {
        return p.y + m.size.y * 0.5 - m.fill * m.size.y;
    }
    const float inner = m.shape == MARK_CIRCLE ? 0 : m.size.y;
    return length(p) - mix(inner, m.size.x, m.fill);
}

// Meters in a pixel, in the direction in which this distance grows
float perPixel(float distance) { return max(length(vec2(dFdx(distance), dFdy(distance))), 1e-6); }
#endif
