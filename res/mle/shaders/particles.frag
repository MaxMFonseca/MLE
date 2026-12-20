#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/gbuffer.glsl"
#include "mle/shaders/particles.h"

MLE_PUSH(ParticlesPC, pc)
layout(location = 0) in vec2 place;
layout(location = 1) flat in uint number;
layout(location = 2) flat in vec4 color;
layout(location = 3) flat in float cover;
layout(location = 0) out vec4 result;

void main() {
    const ParticleData one = pc.particles.data[number];
    vec4 shape = vec4(1);
    if (one.picture != 0) {
        // No smaller mip than one in which a frame still has some texels, and none of the frame beside it
        const vec2 size = vec2(textureSize(mleTexture2D(one.picture), 0));
        vec2 uv = vec2(one.frame + (place.x * 0.5 + 0.5) * one.frame_width, 0.5 - place.y * 0.5);
        const vec2 dx = dFdx(uv) * size;
        const vec2 dy = dFdy(uv) * size;
        const float smallest = one.frame_width < 1 ? max(log2(one.frame_width * size.x) - 2, 0) : 16;
        const float mip = clamp(0.5 * log2(max(max(dot(dx, dx), dot(dy, dy)), 1e-12)), 0, smallest);
        const float edge = min(0.5 * exp2(ceil(mip)) / size.x, one.frame_width * 0.5);
        uv.x = clamp(uv.x, one.frame + edge, one.frame + one.frame_width - edge);
        shape = mleTex2D(one.picture, LINEAR_CLAMP, uv, mip);
        shape.rgb *= one.is_premultiplied != 0 ? 1 : shape.a;
    } else {
        const float left = max(1 - dot(place, place), 0);
        shape *= left * left;
    }
    // Where it goes into a wall nobody sees a hard line.
    const float behind = mleFetch2D(pc.depth, ivec2(gl_FragCoord.xy), 0).r;
    const float space = view.near / max(behind, 1e-9) - 1 / gl_FragCoord.w;
    shape *= clamp(space / one.soft, 0, 1);
    result = vec4(color.rgb * shape.rgb, color.a * shape.a * cover);
}
