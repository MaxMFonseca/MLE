#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/light.glsl"
#include "mle/shaders/scene.h"

// Adds what surfaces send back of the light from all around.

MLE_PUSH(IndirectPC, pc)
layout(location = 0) out vec4 light;

void main() {
    const ivec2 pixel = ivec2(gl_FragCoord.xy);
    if (!(readDepth(pixel) > 0)) {
        discard;
        return;
    }
    const Surface s = readSurface(pixel);
    // Nobody has calculated any for the guard band, but bloom looks at it.
    const ivec2 first = ivec2(view.guard);
    const ivec2 last = first + ivec2(view.visible) - 1;
    const vec3 around = pc.light != 0 ? mleFetch2D(pc.light, clamp(pixel, first, last), 0).rgb : indirect(vec2(0), s.normal);
    light = vec4(cleanLight(s.albedo * s.occlusion * around), 0);
}
