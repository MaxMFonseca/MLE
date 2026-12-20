#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/surface.glsl"

// A window. The color of its thing says how much light is behind it: black is none. Parameters: glass, light, power
void surface(SurfaceInput i, inout Surface s, inout float alpha) {
    const float lit = s.albedo.r;
    s.emission = parameterVec4(4).rgb * lit * parameter(8);
    s.albedo = parameterVec4(0).rgb * (1 - 0.8 * min(lit * 3, 1));
    s.roughness = 0.25;
    s.metal = 0;
}
