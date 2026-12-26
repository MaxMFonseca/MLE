#pragma once

#include "Scene.h"

namespace mle::light {
/// A place on a visible surface.
struct Place {
    vec3f pos{0.0F};
    vec3f normal{0.0F, 0.0F, 1.0F};
};

struct WorldRays {
    u32 sky = 4096;   ///< Over the whole hemisphere, and as many again for each glowing box or cylinder.
    u32 light = 128;  ///< For each glow and each glowing ball, because the others would miss the small ones.
};

/// The truth, as irradiance: what arrives from everything in the scene, whether the camera sees it or not. That is light from glows, and from the first
/// surface in each direction what Inputs::source has for visible ones. Rays that hit nothing see the sky.
[[nodiscard]] vec3f worldIrradiance(const Scene& scene, const Place& place, const WorldRays& rays = {});
}  // namespace mle::light
