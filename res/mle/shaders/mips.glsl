#ifndef MLE_SHADERS_MIPS_GLSL
#define MLE_SHADERS_MIPS_GLSL

// Between images where one has exactly half the size of the other, or a little more. Each pixel gives the same amount wherever it is, so the sum
// of light stays the same, and nothing flickers when something small moves. For this, the sides of an image are mirrors.
#include "mle/shaders/color.glsl"
#include "mle/shaders/heap.glsl"

// A pixel of the half: the average of 36 pixels, those in the middle count more. The 13 places are from Jorge Jimenez, Next Generation Post
// Processing in Call of Duty: Advanced Warfare, 2014.
vec4 halved(TexId src, ivec2 pixel) {
    const vec2 size = vec2(textureSize(mleTexture2D(src), 0));
    vec4 sum = vec4(0);
    for (int i = 0; i < 13; ++i) {
        const bool inner = i >= 9;
        const ivec2 place = inner ? ivec2(i & 1, (i - 9) >> 1) * 2 - 1 : ivec2(i % 3, i / 3) * 2 - 2;
        const float weight = inner ? 4 : (place.x == 0 ? 2 : 1) * (place.y == 0 ? 2 : 1);
        sum += weight * mleTex2D(src, LINEAR_MIRROR, (vec2(pixel) * 2 + 1 + vec2(place)) / size, 0);
    }
    return sum / 32;
}
// The same for light that has no limit yet. It has to get one before anything is mixed, so this reads all 36 pixels.
vec4 halved(TexId src, ivec2 pixel, float limit) {
    const float outer[6] = float[](1, 1, 2, 2, 1, 1);
    const float inner[6] = float[](0, 1, 1, 1, 1, 0);
    const ivec2 size = textureSize(mleTexture2D(src), 0);
    vec4 sum = vec4(0);
    for (int i = 0; i < 36; ++i) {
        const ivec2 k = ivec2(i % 6, i / 6);
        ivec2 at = pixel * 2 - 2 + k;
        at = max(at, -1 - at);
        at = clamp(min(at, 2 * size - 1 - at), ivec2(0), size - 1);
        const vec4 color = mleFetch2D(src, at, 0);
        sum += (outer[k.x] * outer[k.y] + 4 * inner[k.x] * inner[k.y]) * vec4(cleanLight(color.rgb, limit), color.a);
    }
    return sum / 128;
}

// At a place in the larger one, in pixels like gl_FragCoord
vec4 doubled(TexId small, vec2 place) {
    const vec2 size = vec2(textureSize(mleTexture2D(small), 0));
    vec4 sum = vec4(0);
    for (int i = 0; i < 4; ++i) {
        sum += mleTex2D(small, LINEAR_MIRROR, (place * 0.5 + vec2(i & 1, i >> 1) - 0.5) / size, 0);
    }
    return sum / 4;
}
#endif
