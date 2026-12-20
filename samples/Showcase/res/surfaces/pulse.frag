#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/surface.glsl"

// Light that breathes, and runs up a thing in waves. Parameters: depth, speed
void surface(SurfaceInput i, inout Surface s, inout float alpha) {
    const float wave = 0.5 + 0.5 * sin(view.time * parameter(1) - i.pos.z * 4 + i.pos.x);
    s.emission *= 1 - parameter(0) * wave;
}
