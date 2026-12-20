#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/surface.glsl"

// The clear part of a crystal. Its color is a quarter of its light, see src/Crystals.cpp. uv.x: a number for each face, uv.y: how high it is there
void surface(SurfaceInput i, inout Surface s, inout float alpha) {
    const vec3 light = i.color.rgb * 4;
    const float facing = clamp(dot(i.normal, normalize(view.eye - i.pos)), 0, 1);
    const float edge = pow(1 - facing, 2.5);  // Light gets out where one looks along a face.
    const float face = 0.55 + 0.9 * i.uv.x;   // And each face shows another part of what is inside.
    s.emission = light * (0.42 * face * mix(1.25, 0.6, i.uv.y) + 1.5 * edge) + dot(light, vec3(0.3)) * 0.25 * edge;
    s.albedo = vec3(0.05);
    alpha = clamp(0.38 + 0.25 * i.uv.x + 0.45 * edge, 0, 1);
}
