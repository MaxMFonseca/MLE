#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/fog.glsl"

// Over everything in the images of GBuffer, mixed with what is there

layout(location = 0) out vec4 color;

void main() {
    const float depth = readDepth(ivec2(gl_FragCoord.xy));
    // Where nobody has drawn anything, it is the direction of the ray, and far enough away.
    const vec4 p = view.view_proj_inv * vec4(gl_FragCoord.xy / view.size * 2 - 1, depth, 1);
    const vec4 fog = fogAt(gl_FragCoord.xy / view.size, depth > 0 ? p.xyz / p.w : view.eye + p.xyz * 1e5);
    if (!(fog.a > 0)) {
        discard;
        return;
    }
    color = vec4(cleanLight(fog.rgb), fog.a);
}
