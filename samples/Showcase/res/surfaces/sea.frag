#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/surface.glsl"
#include "shaders/noise.glsl"
#include "shaders/sky.glsl"

// The sea of src/Land.cpp. uv.x: how deep it is here, below 0 on land. uv.y: how high the waves are. The color of a vertex is that of the water, and its alpha
// how white it gets at the beach. Parameters: clear, sky
void surface(SurfaceInput i, inout Surface s, inout float alpha) {
    const float t = view.time;
    const vec2 p = i.pos.xy;
    const float pixel = max(length(dFdx(p)), length(dFdy(p)));  // In meters
    vec2 slope = vec2(0);
    for (int n = 0; n < 7; ++n) {
        const float angle = float(n) * 2.4 + 0.4;
        const float many = 0.55 * pow(1.45, float(n));  // Radians per meter
        const vec2 dir = vec2(cos(angle), sin(angle));
        // Waves that are smaller than some pixels would only glitter.
        const float seen = 1 - smoothstep(0.1, 0.45, pixel * many);
        slope += dir * cos(dot(dir, p) * many + 0.8 * sin(0.31 * dot(dir.yx, p) + n) - t * sqrt(9.8 * many) * 0.55) * (0.35 + 0.65 / (1 + n)) * seen;
    }
    slope *= 1.6 * i.uv.y;

    // Each wave comes a bit up the beach and goes back.
    const float uneven = noise(p * 0.35);
    const float swash = 0.045 + 0.045 * sin(t * 0.9 + 9 * uneven);
    const float depth = i.uv.x + swash - 0.05;
    const float shore = smoothstep(0, 0.03, depth);

    s.normal = normalize(vec3(-slope, 1));
    const float deep = 1 - exp(-max(depth, 0) / parameter(0));
    s.albedo = i.color.rgb * mix(vec3(0.75, 0.95, 0.9), vec3(0.1, 0.26, 0.4), deep);
    alpha = mix(0.22, 0.96, deep);

    // White lines that come to the beach
    const float far = i.uv.x + 0.25 * (uneven - 0.5);
    const float rough = noise(p * 2.6 + vec2(t * 0.15, 0)) * 0.6 + noise(p * 6 - vec2(0, t * 0.2)) * 0.4;
    const float line = above(0.8, sin(far * 9 + t * 0.9) * 0.5 + 0.5 + 0.35 * (rough - 0.5), 0.04) * (1 - smoothstep(0.25, 0.85, far));
    const float edge = 1 - smoothstep(0.03, 0.10 + 0.07 * rough, depth);
    const float foam = max(edge, line * above(0.42, rough, 0.05)) * i.color.a;
    s.albedo = mix(s.albedo, vec3(0.92, 0.96, 0.96), foam);
    s.normal = normalize(mix(s.normal, vec3(0, 0, 1), 0.7 * foam));
    s.roughness = mix(s.roughness, 0.9, foam);
    alpha = mix(alpha, 0.92, foam);

    const vec3 to_eye = normalize(view.eye - i.pos);
    const float facing = clamp(dot(s.normal, to_eye), 0, 1);
    vec3 mirrored = reflect(-to_eye, s.normal);
    mirrored = normalize(vec3(mirrored.xy, abs(mirrored.z)));
    const float mirror = (0.02 + 0.98 * pow(1 - facing, 5)) * (1 - foam);
    s.emission += skyAt(mirrored) * parameter(1) * mirror;
    alpha = mix(alpha, 1, mirror) * shore;
}
