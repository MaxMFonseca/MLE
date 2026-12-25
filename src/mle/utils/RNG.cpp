#include "RNG.h"

#include <algorithm>
#include <random>
#include <utility>

#include "mle/utils/Utils.h"

namespace mle {
RNG::RNG() {
    std::random_device device;
    reseed((as<u64>(device()) << 32U) | device());
}

void RNG::reseed(u64 seed) {
    constexpr u64 STREAM = 0xda3e39cb94b95bdbULL;
    state_ = 0;
    inc_ = (STREAM << 1U) | 1U;
    next();
    state_ += seed;
    next();
}

u32 RNG::next() {
    const u64 old = state_;
    state_ = (old * 6364136223846793005ULL) + inc_;
    const auto xorshifted = as<u32>(((old >> 18U) ^ old) >> 27U);
    const auto rot = as<u32>(old >> 59U);
    return (xorshifted >> rot) | (xorshifted << ((32U - rot) & 31U));
}

u64 RNG::below(u64 max) {
    if (max == mle::max<u64>()) {
        return next64();
    }
    // Values above the last full round would make the first results more likely, so they are thrown away.
    const u64 count = max + 1;
    const u64 limit = mle::max<u64>() - ((mle::max<u64>() % count) + 1) % count;
    u64 v = next64();
    while (v > limit) {
        v = next64();
    }
    return v % count;
}

i64 RNG::rngi(i64 min, i64 max) {
    if (min > max) {
        std::swap(min, max);
    }
    // Unsigned, because the distance can be larger than the largest i64.
    return as<i64>(as<u64>(min) + below(as<u64>(max) - as<u64>(min)));
}

u64 RNG::rngu(u64 min, u64 max) {
    if (min > max) {
        std::swap(min, max);
    }
    return min + below(max - min);
}

f32 RNG::rngf(f32 min, f32 max) {
    if (min > max) {
        std::swap(min, max);
    }
    // 24 bits are all a float has. The result can still round up to max.
    const f32 part = as<f32>(next() >> 8U) * 0x1.0p-24F;
    const f32 size = max - min;  // Can be larger than the largest float.
    const f32 v = size <= mle::max<f32>() ? min + (size * part) : (min * (1.0F - part)) + (max * part);
    return v < max ? v : std::max(min, std::nextafter(max, min));
}

bool RNG::maybe(f32 chance) {
    return rngf() < chance;
}
}  // namespace mle
