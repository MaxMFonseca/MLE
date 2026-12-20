#ifndef SHOWCASE_NOISE_GLSL
#define SHOWCASE_NOISE_GLSL

// Always the same numbers from 0 to 1, that change slowly from place to place: about once in each unit.
float hash(vec2 cell) {
    vec3 p = fract(vec3(cell.xyx) * 0.1031);
    p += dot(p, p.yzx + 33.33);
    return fract((p.x + p.y) * p.z);
}
float noise(vec2 p) {
    const vec2 cell = floor(p);
    const vec2 f = p - cell;
    const vec2 w = f * f * (3 - 2 * f);
    const float low = mix(hash(cell), hash(cell + vec2(1, 0)), w.x);
    const float high = mix(hash(cell + vec2(0, 1)), hash(cell + vec2(1, 1)), w.x);
    return mix(low, high, w.y);
}
// 0 below the edge and 1 above it, exactly one pixel wide, or `soft`
float above(float edge, float value, float soft) {
    const float half_width = max(0.7 * fwidth(value), soft);
    return smoothstep(edge - half_width, edge + half_width, value);
}
#endif
