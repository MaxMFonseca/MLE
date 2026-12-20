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
#include "mle/shaders/normal.glsl"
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

#ifdef MLE_DRAWS_SURFACES
layout(location = 0) out vec4 mle_albedo;
layout(location = 1) out vec4 mle_normal;
layout(location = 2) out vec4 mle_emission;
layout(location = 3) out vec4 mle_extra;

void writeSurface(Surface s) {
    mle_albedo = vec4(s.albedo, s.occlusion);
    // 511 of 1023 is the middle, so flat ground and straight walls are exact.
    mle_normal = vec4(packNormal10(s.normal), s.roughness, float(s.occluder) / 3);
    mle_emission = vec4(s.emission, 1);
    mle_extra = vec4(clamp(vec2(s.metal, s.glow), 0, 1), 0, 0);
}
#endif

// By how many pixels something has moved in the picture that is at `pos` now, and was at `before` in the last one
vec2 motionOf(vec3 pos, vec3 before) {
    const vec4 now = view.still_view_proj * vec4(pos, 1);
    const vec4 last = view.last_view_proj * vec4(before, 1);
    return last.w > 0 ? 0.5 * view.size * (now.xy / now.w - last.xy / last.w) : vec2(0);
}
// The same for a thing that moves by itself. 0: it was there in the last picture too, and stood still.
vec2 motionAt(ivec2 pixel) { return mleFetch2D(view.gbuffer.extra, pixel, 0).ba; }
bool hasStood(ivec2 pixel) { return motionAt(pixel) == vec2(0); }

// 1 is close, and 0 is far away: nobody has drawn anything there.
float readDepth(ivec2 pixel) { return mleFetch2D(view.gbuffer.depth, pixel, 0).r; }

Surface readSurface(ivec2 pixel) {
    const vec4 albedo = mleFetch2D(view.gbuffer.albedo, pixel, 0);
    const vec4 normal = mleFetch2D(view.gbuffer.normal, pixel, 0);
    const vec4 extra = mleFetch2D(view.gbuffer.extra, pixel, 0);
    Surface s;
    s.albedo = albedo.rgb;
    s.occlusion = albedo.a;
    s.normal = unpackNormal10(normal.xy);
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
