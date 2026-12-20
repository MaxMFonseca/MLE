#pragma once

#include "mle/core/Jobs.h"

namespace mle::light {
/// Calls fn(begin, end) for parts of 0..count. On all workers when Jobs runs, otherwise here.
template <typename F>
void parallelFor(usize count, usize grain, F&& fn) {
    if (Jobs::running()) {
        Jobs::i().parallelFor("LightKit", count, grain, std::forward<F>(fn));
    } else if (count > 0) {
        std::forward<F>(fn)(usize{0}, count);
    }
}
}  // namespace mle::light
