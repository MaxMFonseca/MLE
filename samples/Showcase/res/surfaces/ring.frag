#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/surface.glsl"

// The ring of src/Brush.cpp. uv.x counts its dashes, and uv.y says how much somebody works with it. Parameters: color, light
void surface(SurfaceInput i, inout Surface s, inout float alpha) {
    const float dash = fract(i.uv.x);
    const float edge = max(fwidth(i.uv.x), 1e-4);
    const float line = smoothstep(0, edge, dash) * (1 - smoothstep(0.72 - edge, 0.72, dash));
    // As bright as things around it, by day and by night, and a bit more
    s.emission = parameterVec4(0).rgb * parameter(4) * (max(view.light.sky, vec3(0.05)) + 0.35 * view.light.sun);
    s.albedo = vec3(0);
    alpha = mix(0.55 * line, 1, i.uv.y);
}
