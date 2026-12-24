#pragma once

#include <algorithm>
#include <cmath>
#include <concepts>
#include <limits>

namespace mle {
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
