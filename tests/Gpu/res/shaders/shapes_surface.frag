#version 460
#extension GL_GOOGLE_include_directive : require
#define MLE_DRAWS_SURFACES
#include "mle/gbuffer.glsl"
#include "shaders/shapes.glsl"

void main() {
    vec3 pos;
    vec3 normal;
    const uint index = trace(pos, normal);
    if (index == NOTHING) {
        discard;
        return;
    }
    const Shape shape = pc.shapes.data[index];
    writeSurface(Surface(shape.albedo, shape.occlusion, normal, shape.roughness, shape.emission, shape.glow, shape.metal, shape.occluder));
    gl_FragDepth = depthOf(pos);
}
