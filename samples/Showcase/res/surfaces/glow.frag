#version 460
#extension GL_GOOGLE_include_directive : require
#include "mle/surface.glsl"

// It glows in the color that the game gives to it. Parameters: power
void surface(SurfaceInput i, inout Surface s, inout float alpha) { s.emission = i.color.rgb * parameter(0); }
