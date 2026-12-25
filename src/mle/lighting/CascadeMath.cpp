#include "CascadeMath.h"

#include <algorithm>
#include <cmath>
#include <glm/gtc/constants.hpp>

#include "mle/core/Assert.h"
#include "mle/core/Logger.h"
#include "mle/utils/Utils.h"

namespace mle::cascades {
namespace {
/// Never below 0.
i32 modulo(i32 a, i32 b) {
    return ((a % b) + b) % b;
}

/// log2 of the texels between two rays.
f32 mipOf(const Level& level, f32 distance) {
    return std::log2(std::max(1.0F, distance * glm::two_pi<f32>() / as<f32>(level.dirs)));
}

/// Integral of insideShare().
f32 insideSum(f32 to_border) {
    if (to_border <= 0.0F) {
        return 0.0F;
    }
    return to_border < BORDER ? to_border * to_border / (2.0F * BORDER) : to_border - (0.5F * BORDER);
}

/// Average of insideShare() around a place.
f32 insideAverage(f32 to_border, f32 radius) {
    return (insideSum(to_border + radius) - insideSum(to_border - radius)) / (2.0F * radius);
}

Result validate(const Layout::CI& ci) {
    const vec2u size = ci.visible;
    const vec2u sorted{std::max(size.x, size.y), std::min(size.x, size.y)};
    if (sorted.y < MIN_SIDE || sorted.x > MAX_SIZE.x || sorted.y > MAX_SIZE.y) {
        MLE_E("Indirect light: a picture of {}x{} pixels isn't possible, only {}x{} to {}x{}", size.x, size.y, MIN_SIDE, MIN_SIDE, MAX_SIZE.x, MAX_SIZE.y);
        return Result::OUT_OF_RANGE;
    }
    if (ci.guard > sorted.y) {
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

vec2u Level::texelOf(vec2u probe, vec2u picture) const {
    return vec2u{glm::clamp(first + (vec2i{probe} * as<i32>(spacing)), vec2i{0}, vec2i{picture} - 1)};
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

u64 Layout::bytes() const {
    // Solid, source, emission and normal, then the light of the air and its place with a third more for the mips
    constexpr u64 SMALL_PICTURES = 8 + 4 + 4 + 4;
    constexpr u64 AIR = 4 + 8;
    const u64 texels = as<u64>(size.x) * size.y;
    const u64 air_texels = as<u64>(airSize().x) * airSize().y;
    u64 ret = (texels * SMALL_PICTURES) + (air_texels * AIR * 4 / 3) + (as<u64>(level[0].probes()) * LIGHT_BYTES);
    for (const Level& one : all()) {
        ret += (as<u64>(one.probes()) * sizeof(CascadeProbeData)) + (&one != level.data() ? as<u64>(one.storedRays()) * RAY_BYTES : 0);
    }
    return ret;
}

Walk::Walk(const Level& level, f32 place, f32 move, f32 texel_length) :
    u((std::floor(place) + 0.5F - place) / move),
    length(texel_length),
    texel(texel_length) {
    u += length * std::ceil((std::max(level.begin, (0.5F * length) + 1e-3F) - u) / length);
    grow();
}

void Walk::next() {
    u += length;
    grow();
}

void Walk::grow() {
    while (doubled < 2 && u > (doubled == 0 ? LONG_AFTER : LONGER_AFTER)) {
        ++doubled;
        length *= 2.0F;
        u += 0.25F * length;
    }
}

f32 Walk::look() const {
    return u - (0.25F * texel);
}

f32 share(const Level& level, f32 distance) {
    return level.ramp_to == inf<f32>() ? 1.0F : std::clamp((level.ramp_to - distance) / (level.ramp_to - level.ramp_from), 0.0F, 1.0F);
}

f32 restAfter(const Level& level, f32 distance, f32 around) {
    if (level.ramp_to == inf<f32>()) {
        return 0.0F;
    }
    // Average distance behind a border, 0 for what is before it
    const auto after = [&](f32 border) {
        const f32 rest = distance + around - border;
        if (rest <= 0.0F) {
            return 0.0F;
        }
        return rest >= 2.0F * around ? distance - border : rest * rest / (4.0F * around);
    };
    return (after(level.ramp_from) - after(level.ramp_to)) / (level.ramp_to - level.ramp_from);
}

u32 slotOf(const Level& level, f32 tangent, f32 distance) {
    if (tangent < 0.0F) {
        return 0;
    }
    if (distance < level.near_until) {
        return 3;
    }
    return tangent < LOW_LIGHT ? 1 : 2;
}

f32 insideShare(f32 to_border) {
    return std::clamp(to_border / BORDER, 0.0F, 1.0F);
}

f32 outsideShare(vec2f place, f32 radius, vec2u size) {
    const vec2f right = vec2f{size} - place;
    return 1.0F - (insideAverage(place.x, radius) * insideAverage(right.x, radius) * insideAverage(place.y, radius) * insideAverage(right.y, radius));
}

u32 airMip(const Level& level, f32 distance) {
    return std::min(as<u32>(mipOf(level, distance)), AIR_MIPS - 2);
}

f32 airMix(const Level& level, f32 distance, u32 mip) {
    return std::clamp((2.0F * (mipOf(level, distance) - as<f32>(mip))) - 0.5F, 0.0F, 1.0F);
}

f32 planeWeight(f32 off) {
    return std::exp(std::max(-50.0F, off < 0.0F ? BEHIND * off : -IN_FRONT * off));
}

f32 wrap(f32 cos) {
    const f32 x = std::max(0.0F, 1.0F - (2.0F * cos));
    return x * (0.188F + (1.003F * std::sqrt(x)));
}
}  // namespace mle::cascades
