#include "Grading.h"

#include <algorithm>
#include <cmath>

namespace mle {
Grading Grading::mix(const Grading& a, const Grading& b, f32 t) {
    return {
        .bloom = std::lerp(a.bloom, b.bloom, t),
        .bloom_size = std::lerp(a.bloom_size, b.bloom_size, t),
        .temperature = std::lerp(a.temperature, b.temperature, t),
        .contrast = std::lerp(a.contrast, b.contrast, t),
        .saturation = std::lerp(a.saturation, b.saturation, t),
        .shadows = Color::mix(a.shadows, b.shadows, t),
        .lights = Color::mix(a.lights, b.lights, t),
        .vignette = std::lerp(a.vignette, b.vignette, t),
    };
}

GradingPC Grading::table() const {
    const auto within = [](f32 value, f32 min, f32 max, f32 neutral) { return std::isfinite(value) ? std::clamp(value, min, max) : neutral; };
    const auto tint = [&](const Color& color) {
        const vec3f light{color.toLinear()};
        return vec3f{within(light.r, 0.0F, 100.0F, 1.0F), within(light.g, 0.0F, 100.0F, 1.0F), within(light.b, 0.0F, 100.0F, 1.0F)};
    };
    // As much brighter in red as an evening is, and as bright as before
    const vec3f white = glm::exp2(within(temperature, -1.0F, 1.0F, 0.0F) * vec3f{0.5F, 0.0F, -0.8F});
    return {
        .white = white / glm::dot(white, vec3f{0.2126F, 0.7152F, 0.0722F}),
        .contrast = within(contrast, 0.1F, 10.0F, 1.0F),
        .shadows = tint(shadows),
        .saturation = within(saturation, 0.0F, 10.0F, 1.0F),
        .lights = tint(lights),
        .dst = 0,
    };
}
}  // namespace mle
