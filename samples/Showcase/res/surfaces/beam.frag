#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/surface.glsl"

// Light that air makes visible, in the shape of a long cone: src/Lighthouse.cpp. Only its front is drawn, and from there the way through it is known, so it is
// bright in the middle and has no edges. uv.x: from 0 at the lamp to 1 at the end. The color of its thing says how much light there is.
// Parameters: light, power, thick
void surface(SurfaceInput i, inout Surface s, inout float alpha) {
    const vec3 to_eye = view.eye - i.pos;
    const float across = abs(dot(i.normal, normalize(to_eye)));
    const float along = 1 - i.uv.x;
    const float much = s.albedo.r * pow(across, 1.6) * along * along / (0.6 + 3 * i.uv.x) * smoothstep(3, 14, length(to_eye));
    s.emission = parameterVec4(0).rgb * parameter(4);
    s.albedo = vec3(0);
    alpha = clamp(much * parameter(5), 0, 1);
}
