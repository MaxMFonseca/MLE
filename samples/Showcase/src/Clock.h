#pragma once

#include <cmath>

#include "mle/core/Core.h"

namespace showcase {
using namespace mle;

/// The time of the day from one hour to another, also when midnight is between them. Hours can be more than 24.
[[nodiscard]] inline bool isBetween(f32 hour, f32 from, f32 to) {
    const auto after = [from](f32 at) { return std::fmod(at - from + 48.0F, 24.0F); };
    return after(hour) < after(to);
}
}  // namespace showcase
