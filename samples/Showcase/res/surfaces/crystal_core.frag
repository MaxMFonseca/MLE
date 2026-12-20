#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/surface.glsl"

// What glows in the middle of a crystal. Its color is a quarter of its light, see src/Crystals.cpp. uv.x: a number for each face, uv.y: how high it is there
void surface(SurfaceInput i, inout Surface s, inout float alpha) {
    const vec3 light = i.color.rgb * 4;
    // Hot at its foot
    s.emission = light * mix(2.6, 0.9, i.uv.y) * (0.8 + 0.4 * i.uv.x) + dot(light, vec3(0.3)) * 0.5 * (1 - i.uv.y);
    s.albedo = vec3(0.03);
}
