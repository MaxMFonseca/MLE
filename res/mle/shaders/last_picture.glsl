#ifndef MLE_SHADERS_LAST_PICTURE_GLSL
#define MLE_SHADERS_LAST_PICTURE_GLSL
#include "mle/gbuffer.glsl"

// For passes that mix a picture with those before it

// Very bright pixels count less, or one of them would outshine all others.
vec3 squeeze(vec3 c) { return c / (1 + max(c.r, max(c.g, c.b))); }
vec3 unsqueeze(vec3 c) { return c / max(1 - max(c.r, max(c.g, c.b)), 1e-4); }

// The last picture between its pixels, without getting softer each time: Catmull-Rom with nine samples
vec4 lastAt(TexId last, vec2 at) {
    const vec2 middle = floor(at - 0.5) + 0.5;
    const vec2 f = at - middle;
    const vec2 w0 = f * (-0.5 + f * (1 - 0.5 * f));
    const vec2 w1 = 1 + f * f * (-2.5 + 1.5 * f);
    const vec2 w2 = f * (0.5 + f * (2 - 1.5 * f));
    const vec2 w3 = f * f * (-0.5 + 0.5 * f);
    const vec2 w12 = w1 + w2;
    const vec2 places[3] = vec2[](middle - 1, middle + w2 / w12, middle + 2);
    const vec2 weights[3] = vec2[](w0, w12, w3);
    vec4 sum = vec4(0);
    for (int i = 0; i < 9; ++i) {
        const ivec2 k = ivec2(i % 3, i / 3);
        sum += weights[k.x].x * weights[k.y].y * mleTex2D(last, LINEAR_CLAMP, vec2(places[k.x].x, places[k.y].y) / view.size, 0);
    }
    return max(sum, 0);
}
#endif
