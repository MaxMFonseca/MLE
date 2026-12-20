#pragma once

#include <algorithm>
#include <cmath>
#include <type_traits>

#include "Types.h"

namespace mle {
/// Moves a value towards a target, half of the way in every half_life seconds. Many small steps end where one large step does.
/// For floats, vectors and everything else with + - and * f32. A half_life of 0 is there at once.
/// Not for a place far away from 0: at 10,000 a float is too coarse for the last centimetres. Let the way that is left approach 0 instead.
template <typename T>
    requires(!std::is_integral_v<T>)  // It would never arrive.
[[nodiscard]] T approach(T value, std::type_identity_t<T> target, f32 dt, f32 half_life) {
    if (!(dt > 0.0F)) {
        return value;
    }
    return half_life > 0.0F ? target + ((value - target) * std::exp2(-dt / half_life)) : target;
}

/// Curves from 0 to 1. `in` starts slowly, `out` ends slowly. What is below 0 or above 1 counts as 0 or 1.
/// const f32 size = std::lerp(0.5F, 1.0F, ease::outBack(age / 0.3F));
namespace ease {
constexpr f32 linear(f32 t) {
    return t > 0.0F ? std::min(t, 1.0F) : 0.0F;  // NaN is 0
}

constexpr f32 inQuad(f32 t) {
    t = linear(t);
    return t * t;
}
constexpr f32 outQuad(f32 t) {
    return 1.0F - inQuad(1.0F - t);
}
constexpr f32 inOutQuad(f32 t) {
    return t < 0.5F ? 0.5F * inQuad(2.0F * t) : 0.5F + (0.5F * outQuad((2.0F * t) - 1.0F));
}

constexpr f32 inCubic(f32 t) {
    t = linear(t);
    return t * t * t;
}
constexpr f32 outCubic(f32 t) {
    return 1.0F - inCubic(1.0F - t);
}
constexpr f32 inOutCubic(f32 t) {
    return t < 0.5F ? 0.5F * inCubic(2.0F * t) : 0.5F + (0.5F * outCubic((2.0F * t) - 1.0F));
}

/// Goes back a little first, by a tenth.
constexpr f32 inBack(f32 t) {
    t = linear(t);
    return t * t * ((2.70158F * t) - 1.70158F);
}
/// Goes a tenth too far, and comes back.
constexpr f32 outBack(f32 t) {
    return 1.0F - inBack(1.0F - t);
}

/// Falls down and jumps three times.
constexpr f32 outBounce(f32 t) {
    t = linear(t) * 2.75F;
    if (t < 1.0F) {
        return t * t;
    }
    if (t < 2.0F) {
        return ((t - 1.5F) * (t - 1.5F)) + 0.75F;
    }
    if (t < 2.5F) {
        return ((t - 2.25F) * (t - 2.25F)) + 0.9375F;
    }
    return ((t - 2.625F) * (t - 2.625F)) + 0.984375F;
}
}  // namespace ease
}  // namespace mle
