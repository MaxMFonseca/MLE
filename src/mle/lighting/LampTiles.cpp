#include "LampTiles.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <functional>

namespace mle {
namespace {
/// Slopes between which a circle is seen from 0. The first number is its place across the direction in which it is seen.
vec2f slopesOf(vec2f center, f32 radius) {
    const f32 left = (center.y * center.y) - (radius * radius);
    if (center.y <= 0.0F || left <= 0.0F) {
        return {-inf<f32>(), inf<f32>()};  // It gets to the plane of the eye.
    }
    const f32 half = radius * std::sqrt((center.x * center.x) + left);
    return vec2f{(center.x * center.y) - half, (center.x * center.y) + half} / left;
}

/// Of the tiles from the first to the last one that has something between two slopes. `count` is how many there are in this direction.
vec2i tilesBetween(vec2f slopes, f32 pixels, f32 focal, i32 count) {
    const vec2f tiles = (slopes * focal + (pixels * 0.5F)) / as<f32>(LAMP_TILE);
    // In this order, because infinite numbers are no tiles.
    return {glm::floor(glm::clamp(tiles, vec2f{0.0F, -1.0F}, vec2f{as<f32>(count), as<f32>(count) - 1.0F}))};
}
}  // namespace

LampTiles::Seen LampTiles::see(const Lamp& lamp, const ViewData& view) {
    const vec2f edge = view.size * 0.5F / view.focal;  // Slopes of the rays at the edges of the picture
    const vec2f lengths = glm::sqrt(1.0F + (edge * edge));
    const vec3f p{view.view * vec4f{lamp.pos, 1.0F}};
    const vec3f pos{p.x, -p.y, -p.z};
    // How far the lamp is inside of the four sides of what the camera sees, where 1 is in the middle and 0 is so far outside that its light
    // ends at the picture. And the same for the plane of the eye.
    const vec2f inside = (((pos.z * edge) - glm::abs(vec2f{pos})) / lengths) + lamp.reach;
    const vec2f middle = glm::max((pos.z * edge / lengths) + lamp.reach, 1e-6F);
    const vec2f across = glm::max(inside / middle, 0.0F);
    const f32 in_front = glm::clamp((pos.z / lamp.reach) + 1.0F, 0.0F, 1.0F);
    const vec3f color = lightColor(lamp.color, lamp.power);
    const f32 weight = std::max({color.r, color.g, color.b}) * across.x * across.y * in_front;
    // The sum, because std::max() can forget a channel that is no number.
    const bool makes_sense = weight > 0.0F && std::isfinite(weight + color.r + color.g + color.b) && lamp.reach > 0.0F;
    return {.lamp = &lamp, .pos = pos, .weight = makes_sense ? weight : 0.0F};
}

f32 LampTiles::weightOf(const Lamp& lamp, const ViewData& view) {
    return see(lamp, view).weight;
}

f32 LampTiles::lightIn(const Lamp& lamp, const ViewData& view) {
    const Seen seen = see(lamp, view);
    if (seen.weight <= 0.0F) {
        return 0.0F;
    }
    const vec2f edge = view.size * 0.5F / view.focal;
    const vec2f beside = (glm::abs(vec2f{seen.pos}) - (seen.pos.z * edge)) / glm::sqrt(1.0F + (edge * edge));
    const f32 outside = std::max({beside.x, beside.y, -seen.pos.z, 0.0F});
    const vec3f color = lightColor(lamp.color, lamp.power);
    const f32 left = std::max(1.0F - std::pow(outside / lamp.reach, 4.0F), 0.0F);
    // The floor around a lamp is bright for some meters, and that is a smaller part of the picture the farther away it is.
    constexpr f32 AROUND = 5.0F;
    const f32 far = std::max(seen.pos.z, 0.0F) / AROUND;
    return std::max({color.r, color.g, color.b}) * left * left / (1.0F + (outside * outside)) / (1.0F + (far * far));
}

void LampTiles::build(std::span<const Lamp> lamps, const ViewData& view, std::span<const LampShadow> shadows) {
    constexpr usize FADING = 32;
    find(lamps, view);
    f32 out = 0.0F;   // Lamps with this weight are dark,
    f32 full = 0.0F;  // and with this one they have all of their light.
    if (seen_.size() > MAX_LAMPS) {
        const auto place = [&](usize i) { return seen_.begin() + as<std::ptrdiff_t>(i); };
        std::ranges::nth_element(seen_, place(MAX_LAMPS), std::greater{}, &Seen::weight);
        out = place(MAX_LAMPS)->weight;
        seen_.resize(MAX_LAMPS);
        std::ranges::nth_element(seen_, place(MAX_LAMPS - FADING), std::greater{}, &Seen::weight);
        // Not much more, or a lamp that only just comes into sight would make others darker.
        full = std::min(place(MAX_LAMPS - FADING)->weight, 4.0F * out);
    }

    lamps_.clear();
    tiles_.clear();
    if (!seen_.empty()) {
        const vec2u count = (vec2u{view.size} + LAMP_TILE - 1U) / LAMP_TILE;
        tiles_.resize(usize{count.x} * count.y);
    }
    for (const auto& seen : seen_) {
        const Lamp& lamp = *seen.lamp;
        const f32 left = full > out ? std::min((seen.weight - out) / (full - out), 1.0F) : 1.0F;
        const LampShadow shadow = shadows.empty() ? LampShadow{} : shadows[as<usize>(&lamp - lamps.data())];
        lamps_.push_back({
            .pos = lamp.pos,
            .fade = 1.0F / (lamp.reach * lamp.reach),
            .color = lightColor(lamp.color, lamp.power * left),
            .size2 = lamp.size2(),
            .shadow = shadow.layer,
            .shadow_strength = shadow.strength,
            .pad = {},
        });
        mark(seen, view);
    }
}

void LampTiles::find(std::span<const Lamp> lamps, const ViewData& view) {
    seen_.clear();
    for (const auto& lamp : lamps) {
        if (const Seen seen = see(lamp, view); seen.weight > 0.0F) {
            seen_.push_back(seen);
        }
    }
}

void LampTiles::mark(const Seen& seen, const ViewData& view) {
    const usize index = lamps_.size() - 1;
    const vec2i count{(vec2u{view.size} + LAMP_TILE - 1U) / LAMP_TILE};
    const auto& pos = seen.pos;
    const f32 reach = seen.lamp->reach;
    const vec2i rows = tilesBetween(slopesOf({pos.y, pos.z}, reach), view.size.y, view.focal, count.y);
    for (i32 row = rows.x; row <= rows.y; ++row) {
        // Of the sphere, only the part between the upper and the lower edge of the row matters. When its center is outside of them, that part is in
        // a smaller sphere around the closest place on the edge.
        const vec2f edges = ((vec2f{as<f32>(row), as<f32>(row + 1)} * as<f32>(LAMP_TILE)) - (view.size.y * 0.5F)) / view.focal;
        f32 z = pos.z;
        f32 radius2 = reach * reach;
        for (const f32 side : {1.0F, -1.0F}) {
            const f32 slope = side > 0.0F ? edges.x : edges.y;
            const f32 length = std::sqrt(1.0F + (slope * slope));
            const f32 outside = side * ((slope * pos.z) - pos.y) / length;
            if (outside > 0.0F) {
                z -= side * outside * slope / length;
                radius2 -= outside * outside;
            }
        }
        const vec2i columns = tilesBetween(slopesOf({pos.x, z}, std::sqrt(std::max(radius2, 0.0F))), view.size.x, view.focal, count.x);
        for (i32 column = columns.x; column <= columns.y; ++column) {
            tiles_[(usize{as<u32>(row)} * as<u32>(count.x)) + as<u32>(column)].lamps[index / 32] |= 1U << (index % 32);
        }
    }
}
}  // namespace mle
