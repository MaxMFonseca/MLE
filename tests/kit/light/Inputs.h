#pragma once

#include "Picture.h"
#include "Scene.h"
#include "View.h"

namespace mle::light {
/// The glowing air on the way of one pixel's ray, squeezed into one column. Solid things in front of it or behind it do not matter,
/// so light under a tree crown is there too. Where several effects overlap, the heights are averages, weighted with the brightness.
struct Media {
    vec3f emission{0.0F};  ///< What the camera sees of it: radiance per unit of length, times the length of the column along the ray.
    f32 height = 0.0F;     ///< World z of its middle.
    f32 half = 0.0F;       ///< Half of its vertical size.
};

/// The pictures that a deferred renderer has before it calculates indirect light, exact and without noise. All of them include the guard band.
struct Inputs {
    View view;
    Picture<f32> ground;  ///< Depth of the ground alone.
    Picture<f32> depth;   ///< Depth of everything solid. The same number as in `ground` where the ground is visible.
    Picture<vec3f> normal;
    Picture<vec3f> albedo;
    Picture<Occluder> occluder;
    Picture<u8> moves;        ///< 1 for things that were somewhere else in the last picture
    Picture<vec3f> source;    ///< Radiance that lights other things: emission * gi_scale, and diffuse light of sun and lamps with shadows.
    Picture<vec3f> emission;  ///< The part of it that surfaces send by themselves.
    Picture<Media> media;
    vec3f sun_dir{0.0F, 0.0F, 1.0F};  ///< Points to the sun. Length 1.
    vec3f sky{0.0F};                  ///< For rays that leave the picture upwards.
    vec3f far_ground{0.0F};           ///< For those that leave it downwards.

    /// The place on the surface in the middle of a pixel.
    [[nodiscard]] vec3f position(vec2u pixel) const { return view.eye() + (view.ray(vec2f{pixel} + 0.5F) * depth[pixel]); }
};

/// The camera must not see the horizon. Uses the workers when Jobs runs.
[[nodiscard]] Inputs renderInputs(const Scene& scene, const View& view);
}  // namespace mle::light
