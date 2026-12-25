#include "PictureClock.h"

#include <algorithm>
#include <chrono>
#include <utility>

namespace mle {
StepLength::Clock::duration StepLength::next(const GameTime& time, Clock::time_point now) {
    if (std::exchange(step_, time.step) != time.step) {
        length_ = now - time.at;
    }
    return length_;
}

f32 PictureClock::alpha(const GameTime& time, Clock::duration length, Clock::time_point now) {
    using Seconds = std::chrono::duration<f64>;
    constexpr f64 NEWEST = 0.1;  // How much a single step counts

    if (const u64 before = std::exchange(step_, time.step); before != time.step) {
        // The next step takes about as long. If nobody waited for it, all things would stand still at the end of each step until it comes.
        const f64 seconds = std::clamp(Seconds{length}.count(), 0.0, as<f64>(GameClock::STEP_SECONDS));
        seconds_ += (seconds - seconds_) * (before > 0 ? NEWEST : 1.0);
    }
    const f64 last = as<f64>(time.step);
    const f64 passed = (Seconds{now - time.at}.count() - seconds_) * time.rate;
    // A packet can be a moment behind the last picture, for example after a pause.
    shown_ = std::max(shown_, last - 1.0 + std::clamp(time.progress + passed, 0.0, 1.0));
    return as<f32>(shown_ - (last - 1.0));
}
}  // namespace mle
