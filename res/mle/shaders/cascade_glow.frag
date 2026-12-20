#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/shaders/cascades.glsl"

// Bright in the middle and soft at the edge. See RadianceCascades::In::Media for what the images have.

layout(location = 0) in vec2 place;
layout(location = 1) flat in vec3 light;
layout(location = 2) flat in vec2 heights;
layout(location = 0) out vec4 out_light;
layout(location = 1) out vec4 out_shape;

void main() {
    const vec3 here = light * max(1 - dot(place, place), 0);
    out_light = vec4(here, 0);
    out_shape = brightness(here) * vec4(heights, (gl_FragCoord.xy - 0.5 * vec2(rc.size)) / AIR_TEXELS);
}
