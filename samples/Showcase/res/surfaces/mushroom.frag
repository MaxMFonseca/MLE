#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/surface.glsl"

// The cap of a mushroom. Its color is a quarter of its light, see src/Glimmer.cpp. uv.x goes around it, and uv.y from its edge up to its top.
void surface(SurfaceInput i, inout Surface s, inout float alpha) {
    const vec3 light = i.color.rgb * 4;
    const vec2 cell = vec2(i.uv.x * 7, i.uv.y * 3);
    const float spot = 1 - smoothstep(0.2, 0.34, length(fract(cell) - 0.5));
    s.emission = light * (mix(1.1, 0.35, i.uv.y) + 0.9 * spot);
    s.albedo = mix(vec3(0.2, 0.17, 0.2), vec3(0.5), spot);
}
