#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/surface.glsl"
#include "shaders/noise.glsl"

// Dark stone in layers, wet at the lake, whose water is at z = 0. Nothing of this is a picture. Parameters: dark, light
void surface(SurfaceInput i, inout Surface s, inout float alpha) {
    const vec2 p = i.pos.xy;
    const float large = noise(p * 0.35 + 3);
    const float middle = noise(p * 1.3);
    const float small = noise(p * 5.5 + i.pos.z * 3);
    const float layer = noise(vec2(i.pos.z * 2.6 + 0.8 * middle, 1.7 * large));
    vec3 color = mix(parameterVec4(0).rgb, parameterVec4(4).rgb, clamp(0.1 + 0.45 * layer + 0.35 * large + 0.2 * (small - 0.5), 0, 1));
    const float wet = 1 - smoothstep(0.02, 0.2 + 0.12 * middle, i.pos.z);
    color *= mix(1, 0.6, wet);
    // The camera looks over the rock in front of the cave. Nothing is there, so it ends in the dark.
    color *= 1 - smoothstep(1.0, 1.14, length(p / vec2(16, 12.6))) * (1 - smoothstep(-9, -5, p.y));
    s.roughness = mix(s.roughness, 0.4, wet);
    s.albedo = color;
}
