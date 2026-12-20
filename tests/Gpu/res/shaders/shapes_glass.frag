#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/fog.glsl"
#include "shaders/shapes.glsl"

// Surfaces that are drawn after everything opaque, like water. They get their light and their fog by themselves.

layout(location = 0) out vec4 color;

void main() {
    vec3 pos;
    vec3 normal;
    const uint index = trace(pos, normal);
    if (index == NOTHING) {
        discard;
        return;
    }
    const Shape shape = pc.shapes.data[index];
    const Surface s = Surface(shape.albedo, shape.occlusion, normal, shape.roughness, shape.emission, shape.glow, shape.metal, shape.occluder);
    const vec3 to_eye = normalize(view.eye - pos);
    const vec3 light = s.emission + directLight(s, pos, to_eye) + ambient(s, gl_FragCoord.xy / view.size, to_eye);
    color = vec4(inFog(light, fogAt(gl_FragCoord.xy / view.size, pos)), 1);
    gl_FragDepth = depthOf(pos);
}
