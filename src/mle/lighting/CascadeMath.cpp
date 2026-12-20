#include "CascadeMath.h"

#include <algorithm>
#include <cmath>

#include "mle/core/Assert.h"
#include "mle/core/Logger.h"
#include "mle/utils/Utils.h"

namespace mle::cascades {
namespace {
/// Never below 0.
i32 modulo(i32 a, i32 b) {
    return ((a % b) + b) % b;
}

/// Integral of the part of glowing air that is in the picture, for a place that far away from the border
f32 insideSum(f32 to_border) {
    if (to_border <= 0.0F) {
        return 0.0F;
    }
    return to_border < BORDER ? to_border * to_border / (2.0F * BORDER) : to_border - (0.5F * BORDER);
}

/// Its average around a place
f32 insideAverage(f32 to_border, f32 radius) {
    return (insideSum(to_border + radius) - insideSum(to_border - radius)) / (2.0F * radius);
}

Result validate(const Layout::CI& ci) {
    const vec2u size = ci.visible;
    if (!isPossible(size)) {
        MLE_E("Indirect light: a picture of {}x{} pixels isn't possible, only {}x{} to {}x{}", size.x, size.y, MIN_SIDE, MIN_SIDE, MAX_SIZE.x, MAX_SIZE.y);
        return Result::OUT_OF_RANGE;
    }
    if (ci.guard > std::min(size.x, size.y)) {
        MLE_E("Indirect light: a guard band of {} pixels is more than the smaller side of the picture, {}x{}", ci.guard, size.x, size.y);
        return Result::OUT_OF_RANGE;
    }
    return Result::OK;
}
}  // namespace

Settings Settings::of(GiQuality quality) {
    MLE_CHECK(quality != GiQuality::OFF, "no cascades without indirect light");
    switch (quality) {
        case GiQuality::LOW:
            return {.spacing = 4, .dirs = 16, .reach = 16.0F, .levels = 4};
        case GiQuality::HIGH:
            return {.spacing = 2, .dirs = 32, .reach = 24.0F, .levels = 4};
        case GiQuality::ULTRA:
            // HIGH with one more cascade before it. Its rays are short, so it costs far less than all of them with closer probes
            return {.spacing = 1, .dirs = 16, .reach = 12.0F, .levels = 5};
        default:
            return {};
    }
}

Result Settings::validate() const {
    if (spacing < 1 || spacing > 16) {
        MLE_E("Indirect light: spacing is {}, but only 1 to 16 is possible", spacing);
        return Result::OUT_OF_RANGE;
    }
    if (dirs < 8 || dirs > 64 || dirs % 8 != 0) {
        MLE_E("Indirect light: dirs is {}, but only 8 to 64 in steps of 8 is possible", dirs);
        return Result::OUT_OF_RANGE;
    }
    if (!(reach >= 2.0F * as<f32>(spacing) && reach <= 128.0F)) {
        MLE_E("Indirect light: reach is {}, but only twice the spacing ({}) to 128 is possible", reach, 2 * spacing);
        return Result::OUT_OF_RANGE;
    }
    if (levels < 1 || levels > MAX_LEVELS) {
        MLE_E("Indirect light: levels is {}, but only 1 to {} is possible", levels, MAX_LEVELS);
        return Result::OUT_OF_RANGE;
    }
    return Result::OK;
}

u32 Layout::texelFor(vec2u visible) {
    u32 ret = std::max(1U, (visible.y + (USUAL_ROWS / 2)) / USUAL_ROWS);
    while (visible.x * visible.y / (ret * ret) > MOST_TEXELS) {
        ++ret;
    }
    return ret;
}

Expected<Layout> Layout::make(const Settings& settings, const CI& ci) {
    if (const Result valid_r = settings.validate(); isError(valid_r)) {
        return std::unexpected{valid_r};
    }
    if (const Result valid_r = validate(ci); isError(valid_r)) {
        return std::unexpected{valid_r};
    }

    Layout ret;
    ret.texel = texelFor(ci.visible);
    const auto texel = as<i32>(ret.texel);
    const vec2u extent = ci.visible + (2U * ci.guard);
    ret.size = (extent + ret.texel - 1U) / ret.texel;
    vec2i number{0};  // Of the first texel in the grid that sticks to the ground
    if (texel > 1) {
        // With texels of one pixel all probes would jump by a pixel at once
        ret.shift = {modulo(-ci.ground_moved.x, texel), modulo(-ci.ground_moved.y, texel)};
        number = (-ret.shift - ci.ground_moved) / texel;
        ret.size += 1U;
    }

    ret.levels = settings.levels;
    // The part of the small pictures that needs probes around it. Pixels that have none of their four look one further
    vec2f needed_from = ret.toTexels(vec2f{as<f32>(ci.guard)}) - as<f32>(settings.spacing);
    vec2f needed_to = ret.toTexels(vec2f{ci.guard + ci.visible}) + as<f32>(settings.spacing);
    for (u32 i = 0; i < settings.levels; ++i) {
        Level& level = ret.level[i];
        const auto spacing = as<i32>(settings.spacing << i);
        level.spacing = settings.spacing << i;
        level.dirs = settings.dirs << i;
        level.group = 1U << (settings.levels - 1 - i);
        // The last one that isn't inside of the picture, and the first one that isn't on the other side
        vec2i before = vec2i{modulo(-number.x, spacing), modulo(-number.y, spacing)} - (spacing / 2);
        before -= vec2i{glm::greaterThan(before, vec2i{0})} * spacing;
        const vec2i last = (vec2i{ret.size} - 2 - before + spacing) / spacing;
        const vec2i from = glm::clamp(vec2i{glm::floor((needed_from - 0.5F - vec2f{before}) / as<f32>(spacing))}, vec2i{0}, last - 1);
        const vec2i to = glm::clamp(vec2i{glm::floor((needed_to - 0.5F - vec2f{before}) / as<f32>(spacing))} + 1, vec2i{1}, last);
        level.first = before + (from * spacing);
        level.size = vec2u{to - from + 1};
        needed_from = glm::max(vec2f{level.first}, vec2f{0.0F}) + 0.5F;
        needed_to = glm::min(vec2f{level.first + ((to - from) * spacing)}, vec2f{ret.size} - 1.0F) + 0.5F;

        level.reach = settings.reach * as<f32>(1U << i);
        const bool is_last = i + 1 == settings.levels;
        level.ramp_from = is_last ? inf<f32>() : level.reach * (1.0F - RAMP);
        level.ramp_to = is_last ? inf<f32>() : level.reach * (1.0F + RAMP);
        level.end = level.ramp_to * (1.0F + TAIL);
        if (i > 0) {
            const Level& finer = ret.level[i - 1];
            level.known = finer.ramp_from;
            level.begin = std::max(1.0F, level.known - (EARLY * as<f32>(level.spacing)));
            level.near_until = finer.ramp_to + (NEAR_LIGHT * as<f32>(level.spacing));
        }
    }
    return ret;
}

vec2u Layout::pixelOf(vec2u texel_at, vec2u inside, vec2u extent) const {
    return vec2u{glm::clamp(vec2i{(texel_at * texel) + inside} - shift, vec2i{0}, vec2i{extent} - 1)};
}

f32 outsideShare(vec2f place, f32 radius, vec2u size) {
    const vec2f right = vec2f{size} - place;
    return 1.0F - (insideAverage(place.x, radius) * insideAverage(right.x, radius) * insideAverage(place.y, radius) * insideAverage(right.y, radius));
}

}  // namespace mle::cascades
