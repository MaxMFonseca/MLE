#pragma once

#include <algorithm>
#include <bit>
#include <cmath>
#include <concepts>
#include <limits>

namespace mle {
/// Rounds up to the next power of two (returns same value if already a power of two).
template <std::unsigned_integral T>
constexpr T roundUpToPow2(T v) {
    if (v == 0) {
        return 1;
    }
    return T{1} << (std::bit_width(v - 1));
}

/// How far two results of the same calculation can be apart.
template <std::floating_point T>
struct FloatTolerance {
    static constexpr T REL = T(8) * std::numeric_limits<T>::epsilon();
    static constexpr T ABS = T(1e-6);
};

/// Equal within a tolerance that grows with the numbers. abs is for numbers close to 0.
template <std::floating_point T>
[[nodiscard]] constexpr bool feq(T a, T b, T rel = FloatTolerance<T>::REL, T abs = FloatTolerance<T>::ABS) {
    return a == b || std::abs(a - b) < std::max(rel * std::max(std::abs(a), std::abs(b)), abs);
}
}  // namespace mle
