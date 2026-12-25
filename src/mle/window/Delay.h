#pragma once

#include <SDL3/SDL_timer.h>

#include <chrono>
#include <thread>

#include "mle/utils/Utils.h"

namespace mle {
/// Before the last moment a normal sleep is enough, and it costs much less.
constexpr std::chrono::milliseconds DELAY_PRECISION{2};

/// Returns at this time, and not up to some milliseconds later like the functions of the system. Any thread.
inline void delayUntil(std::chrono::steady_clock::time_point time) {
    std::this_thread::sleep_until(time - DELAY_PRECISION);
    if (const auto now = std::chrono::steady_clock::now(); now < time) {
        SDL_DelayPrecise(as<u64>(std::chrono::nanoseconds{time - now}.count()));
    }
}
}  // namespace mle
