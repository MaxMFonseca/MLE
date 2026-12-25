#pragma once

#include <array>
#include <utility>

#include "Scene.h"

namespace mle::light {
/// A place on a visible surface.
struct Place {
    vec3f pos{0.0F};
    vec3f normal{0.0F, 0.0F, 1.0F};  ///< Of the surface, not of a normal map.
};

/// Light is compared for the normal of the surface and for four that lean 30 degrees away from it, like those of a normal map.
constexpr usize NORMALS = 5;
[[nodiscard]] std::array<vec3f, NORMALS> testNormals(vec3f normal);

/// Irradiance for each of testNormals(). Only light from above the surface counts, even where a normal leans below it.
using Irradiance = std::array<vec3f, NORMALS>;

/// Two axes that are at a right angle to each other and to n.
[[nodiscard]] std::pair<vec3f, vec3f> axesAround(vec3f n);

struct WorldAnswer {
    Irradiance light{};
    /// What glows and glowing objects would add if nothing was in the way. Where that is much, light can leak through walls.
    vec3f kept_out{0.0F};
};

struct WorldRays {
    u32 sky = 4096;   ///< Over the whole hemisphere, and as many again for each glowing box or cylinder.
    u32 light = 128;  ///< For each glow and each glowing ball, because the others would miss the small ones.
};

/// The truth: what arrives from everything in the scene, whether the camera sees it or not. That is light from glows, and from the first
/// surface in each direction what Inputs::source has for visible ones. Rays that hit nothing see the sky.
[[nodiscard]] WorldAnswer worldIrradiance(const Scene& scene, const Place& place, const WorldRays& rays = {});
}  // namespace mle::light
