#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/surface.glsl"
#include "shaders/noise.glsl"

// The lake of src/Lake.cpp. uv.x: how much it glows, uv.y: how deep it is. Its color is a quarter of that of the glow. Parameters: clear, mirror
void surface(SurfaceInput i, inout Surface s, inout float alpha) {
    const float t = view.time;
    const vec2 p = i.pos.xy;
    const float depth = i.uv.y + i.pos.z;
    const float shore = smoothstep(0, 0.035, depth);
    // Waves that are too small for the mesh
    const vec2 small = vec2(noise(p * 2.1 + vec2(0.17, 0.11) * t) - noise(p * 2.1 + 40 - vec2(0.13, 0.19) * t),
                            noise(p * 2.3 + 80 + vec2(-0.15, 0.1) * t) - noise(p * 2.3 + 120 + vec2(0.1, -0.16) * t));
    s.normal = normalize(i.normal + vec3(0.02 * small, 0));

    const float facing = clamp(dot(s.normal, normalize(view.eye - i.pos)), 0, 1);
    const float mirror = mix(parameter(1), 1, pow(1 - facing, 3)) * shore;
    const vec4 above = mirrored(i.pos, s.normal);
    const float deep = 1 - exp(-max(depth, 0) / parameter(0));
    s.albedo = vec3(0.02, 0.05, 0.06);

    // Something small in it that glows, in grains when there is only little of it
    const vec3 light = i.color.rgb * 4;
    const float grain = noise(p * 9 + 0.6 * small) * 0.6 + noise(p * 21 - small) * 0.4;
    const float glow = i.uv.x * mix(smoothstep(0.35, 0.75, grain) * 1.6, 1, 0.4 * i.uv.x * i.uv.x);
    alpha = mix(0.75 * deep, 1, mirror) * shore;
    s.emission = (above.rgb * mirror + light * glow * 1.3 * shore) / max(alpha, 0.05);
}
