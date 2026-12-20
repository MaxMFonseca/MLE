#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/light.glsl"
#include "mle/shaders/scene.h"

// Adds what surfaces send back of the light from all around.

MLE_PUSH(IndirectPC, pc)
layout(location = 0) out vec4 light;

void main() {
    const ivec2 pixel = ivec2(gl_FragCoord.xy);
    const float depth = readDepth(pixel);
    if (!(depth > 0)) {
        discard;
        return;
    }
    const Surface s = readSurface(pixel);
    const vec3 to_eye = normalize(view.eye - worldPos(pixel, depth));
    if (pc.light == 0) {
        light = vec4(cleanLight(ambient(s, vec2(0), to_eye)), 0);
        return;
    }
    // Nobody has calculated any for the guard band, but bloom looks at it.
    const ivec2 first = ivec2(view.guard);
    const ivec2 last = first + ivec2(view.visible) - 1;
    light = vec4(cleanLight(aroundColor(s, to_eye) * mleFetch2D(pc.light, clamp(pixel, first, last), 0).rgb), 0);
}
