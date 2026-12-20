#include "Fog.h"

#include <algorithm>
#include <cmath>

namespace mle {
FogData Fog::data() const {
    static constexpr f32 MOST = 1e9F;                                                                 // Shaders cannot calculate with numbers that have no end.
    const auto within = [](f32 least, f32 value) { return std::min(std::max(least, value), MOST); };  // In this order, because it can be no number.
    const auto positive = [&](f32 value) { return within(0.0F, value); };
    const vec2f size{positive(edge.size.x), positive(edge.size.y)};
    const vec3f light{color.toLinear()};
    const bool has_edge = std::isfinite(edge.center.x) && std::isfinite(edge.center.y) && edge.size.x >= 0.0F && edge.size.y >= 0.0F;
    return {
        .color = {positive(light.r), positive(light.g), positive(light.b)},
        .density = positive(density),
        .height = within(-MOST, height),
        .fade = within(0.001F, fade),
        .haze = positive(haze),
        .clear = positive(clear),
        .edge_center = has_edge ? edge.center : vec2f{0.0F},
        .edge_size = size,
        .edge_radius = std::min({positive(edge.radius), size.x, size.y}),
        .edge_width = has_edge ? positive(edge.width) : 0.0F,
        .patches = std::min(positive(patches), 1.0F),
        .patch_size = within(0.1F, patch_size),
        .wind = std::isfinite(wind.x + wind.y) ? wind : vec2f{0.0F},
        .air = 0,
        .air_near = 0.0F,
        .air_far = 1.0F,
        .air_count = {},
        .air_scale = {},
        .pad = 0,
    };
}
}  // namespace mle
