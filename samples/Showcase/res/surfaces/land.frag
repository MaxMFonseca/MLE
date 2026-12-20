#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/surface.glsl"
#include "shaders/noise.glsl"

// Sand at the sea, grass above it, and rock where it is steep. The alpha of a vertex says how much people walk there. Nothing of this is a picture, so it is
// also right on land that somebody has just made. Parameters: grass, rock, sand
void surface(SurfaceInput i, inout Surface s, inout float alpha) {
    const vec2 p = i.pos.xy;
    const float z = i.pos.z;
    const float large = noise(p * 0.22);
    const float middle = noise(p * 0.9 + 7);
    const float small = noise(p * 4.5);
    const float steep = 1 - normalize(i.normal).z;

    const vec3 grass = parameterVec4(0).rgb;
    const vec3 dry = parameterVec4(8).rgb;
    vec3 color = mix(grass, grass * vec3(1.55, 1.25, 1.1), above(0.52, 0.65 * large + 0.35 * middle, 0.09));
    color *= 0.9 + 0.2 * small;
    const vec3 way = dry * vec3(0.62, 0.56, 0.5) * (0.88 + 0.24 * small);
    color = mix(color, way, above(0.5, i.color.a + 0.3 * (middle - 0.5) + 0.12 * (small - 0.5), 0.05));
    const vec3 sand = dry * (0.93 + 0.14 * small);
    const float beach = 0.62 + 0.4 * (middle - 0.5) + 0.12 * (small - 0.5);
    color = mix(sand, color, above(beach, z, 0.03));
    // Layers of stone that are not quite flat
    const float layer = noise(vec2(z * 3.2 + 0.7 * middle, large * 2));
    const vec3 rock = parameterVec4(4).rgb * (0.72 + 0.45 * layer) * (0.94 + 0.12 * small);
    color = mix(color, rock, above(0.27, steep + 0.1 * (middle - 0.5) + 0.05 * (small - 0.5), 0.02) * above(-0.4, z, 0.2));

    // Wet from the last waves
    const float wet = 1 - smoothstep(0.03, 0.16 + 0.08 * middle, z);
    color *= mix(1, 0.62, wet);
    s.roughness = mix(s.roughness, 0.45, wet * step(0, z));
    if (z < 0) {  // The light that the waves collect on the ground
        const float t = view.time * 0.7;
        const vec2 q = p * 1.5 + 0.6 * vec2(sin(p.y * 1.3 + t), cos(p.x * 1.1 - t));
        const float a = 1 - abs(2 * noise(q + vec2(t * 0.5, 0)) - 1);
        const float b = 1 - abs(2 * noise(q * 1.3 - vec2(0, t * 0.4)) - 1);
        color *= 1 + 0.9 * pow(a * b, 3) * smoothstep(0, -0.25, z);
    }
    s.albedo = color;
}
