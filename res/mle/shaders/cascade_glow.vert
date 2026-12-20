#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/shaders/cascades.glsl"

// A square around each ball of light, in the small pictures

MLE_PUSH(CascadeGlowPC, pc)
layout(location = 0) out vec2 place;  // -1 to 1
layout(location = 1) flat out vec3 light;
layout(location = 2) flat out vec2 heights;

const float SMALLEST = 2;  // Texels

void main() {
    const CascadeGlowData glow = pc.glows.data[gl_InstanceIndex];
    const uint corner = uint[](0, 1, 2, 2, 1, 3)[gl_VertexIndex];
    place = vec2((corner & 1) != 0 ? 1 : -1, (corner & 2) != 0 ? 1 : -1);
    const float depth = dot(glow.center - rc.eye, rc.forward);
    const float texel = depth * float(rc.texel) / rc.focal;  // Its size there
    // Air can only be so bright, so a small and strong ball has to be larger than it is. And rays do not find one that has only a few texels.
    const float radius = max(max(glow.half_width, sqrt(brightness(glow.intensity) * 2 / (PI * 0.9 * AIR_BRIGHTEST))) / texel, SMALLEST);
    // All of it together sends as much as the ball should.
    light = glow.intensity * 2 / (PI * pow2(radius * texel));
    light *= distance(glow.center, rc.eye) / depth;  // At the side of a picture things cover more of it.
    heights = vec2(glow.center.z, glow.half_height) / AIR_UNITS;
    const vec2 at = (toTexels(project(glow.center)) + place * radius) / vec2(rc.size) * 2 - 1;
    gl_Position = depth > 1 ? vec4(at, 0.5, 1) : vec4(0);
}
