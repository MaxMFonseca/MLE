#pragma once

#include <functional>
#include <span>

#include "Inputs.h"
#include "WorldReference.h"

namespace mle::light {
// All of these compare irradiance with a reference, place by place. "Relative" means divided by the reference. Where it is darker than a
// tenth of the average of all places, that tenth is used instead: next to the rest of the picture such places look black, so an error that
// is large compared to nothing is still an error that nobody sees. Red, green and blue are added up. 0.1 is 10%.

struct Errors {
    f32 mean = 0.0F;
    f32 p99 = 0.0F;   ///< Only one of 100 places is worse.
    f32 bias = 0.0F;  ///< Mean with a sign. Above 0 is too bright.
};
/// Endless when a result is not a number.
[[nodiscard]] Errors compare(std::span<const vec3f> results, std::span<const vec3f> truth);

/// Irradiance for a place that is somewhere between the middles of pixels. at_pixel has it for each pixel. Those that show another surface don't count.
[[nodiscard]] vec3f irradianceAt(const Inputs& in, const Place& place, const std::function<vec3f(vec2u)>& at_pixel);
}  // namespace mle::light
