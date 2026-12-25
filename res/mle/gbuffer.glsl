#ifndef MLE_GBUFFER_GLSL
#define MLE_GBUFFER_GLSL

// The images between the surfaces of a world and their light: how a surface is written into them, and how it is read. src/mle/lighting/GBuffer.h
// is the other side.
//
//   #define MLE_DRAWS_SURFACES  // For fragment shaders that draw into them. They have no other outputs.
//   #include "mle/gbuffer.glsl"
//   ... writeSurface(s);
//
//   #include "mle/gbuffer.glsl"  // For the others, when the pass has called GBuffer::sample()
//   ... Surface s = readSurface(pixel);

#include "mle/shaders/color.glsl"
#include "mle/shaders/heap.glsl"
#include "mle/shaders/view.h"

MLE_VIEW(ViewData, view)

// All colors are linear.
struct Surface {
    vec3 albedo;      // Base color: what a white light looks like on it
    float occlusion;  // How much of the light from all around gets to it, from the material
    vec3 normal;      // In the world, with length 1
    float roughness;
    vec3 emission;    // What the camera sees of its own light. It can be far above 1.
    float glow;       // How much of the emission lights the surroundings
    float metal;
    uint occluder;    // OCCLUDER_
};

// A direction as a place in a square from -1 to 1, with straight up in the middle: an octahedron, unfolded.
vec2 packNormal(vec3 n) {
    const float sum = abs(n.x) + abs(n.y) + abs(n.z);
    if (!(sum > 1e-20 && sum < 1e20)) {
        return vec2(0);
    }
    n /= sum;
    return n.z >= 0 ? n.xy : (1 - abs(n.yx)) * vec2(n.x >= 0 ? 1 : -1, n.y >= 0 ? 1 : -1);
}
vec3 unpackNormal(vec2 p) {
    const float z = 1 - abs(p.x) - abs(p.y);
    const float below = max(-z, 0);
    return normalize(vec3(p.x >= 0 ? p.x - below : p.x + below, p.y >= 0 ? p.y - below : p.y + below, z));
}

#ifdef MLE_DRAWS_SURFACES
layout(location = 0) out vec4 mle_albedo;
layout(location = 1) out vec4 mle_normal;
layout(location = 2) out vec4 mle_emission;
layout(location = 3) out vec4 mle_extra;

void writeSurface(Surface s) {
    mle_albedo = vec4(s.albedo, s.occlusion);
    // 511 of 1023 is the middle, so flat ground and straight walls are exact.
    mle_normal = vec4((round(packNormal(s.normal) * 511) + 511) / 1023, s.roughness, float(s.occluder) / 3);
    mle_emission = vec4(s.emission, 1);
    mle_extra = vec4(s.metal, s.glow, 0, 0);
}
#endif

// 1 is close, and 0 is far away: nobody has drawn anything there.
float readDepth(ivec2 pixel) { return mleFetch2D(view.gbuffer.depth, pixel, 0).r; }

Surface readSurface(ivec2 pixel) {
    const vec4 albedo = mleFetch2D(view.gbuffer.albedo, pixel, 0);
    const vec4 normal = mleFetch2D(view.gbuffer.normal, pixel, 0);
    const vec4 extra = mleFetch2D(view.gbuffer.extra, pixel, 0);
    Surface s;
    s.albedo = albedo.rgb;
    s.occlusion = albedo.a;
    s.normal = unpackNormal(vec2(ivec2(normal.xy * 1023 + 0.5) - 511) / 511);  // Whole numbers, so the middle is exact on all cards.
    s.roughness = normal.z;
    s.emission = cleanLight(mleFetch2D(view.gbuffer.emission, pixel, 0).rgb);
    s.glow = extra.g;
    s.metal = extra.r;
    s.occluder = uint(normal.w * 3 + 0.5);
    return s;
}

// The place that is seen in an image, in pixels like gl_FragCoord. Not for depth 0.
vec3 worldPos(vec2 place, float depth) {
    const vec4 p = view.view_proj_inv * vec4(place / view.size * 2 - 1, depth, 1);
    return p.xyz / p.w;
}
// In the middle of a pixel
vec3 worldPos(ivec2 pixel, float depth) { return worldPos(vec2(pixel) + 0.5, depth); }
#endif
