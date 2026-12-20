#include "GameClock.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace mle {
void GameClock::setSpeed(f32 speed) {
    constexpr f32 FASTEST = 4.0F;  // More would drop steps in every turn of the main loop.
    speed_ = speed > 0.0F ? std::lround(std::min(speed, FASTEST) * as<f32>(NORMAL_SPEED)) : 0;
}

void GameClock::resume() {
    paused_ = false;
    single_step_ = false;
}

i64 GameClock::advance(Clock::time_point now) {
    constexpr std::chrono::nanoseconds LONGEST = std::chrono::minutes{1};  // The computer was asleep, and the numbers would get too large.
    const std::chrono::nanoseconds elapsed = std::clamp<std::chrono::nanoseconds>(now - now_.value_or(now), {}, LONGEST);
    now_ = now;
    if (stands()) {
        return 0;
    }
    rest_ += elapsed.count() * STEPS_PER_SECOND * speed_;
    const i64 dropped = std::max<i64>((rest_ / STEP) - MAX_CATCH_UP, 0);
    rest_ -= dropped * STEP;
    return dropped;
}

bool GameClock::next() {
    if (held_) {
        return false;
    }
    if (!std::exchange(single_step_, false)) {
        if (paused_ || speed_ == 0 || rest_ < STEP) {
            return false;
        }
        rest_ -= STEP;
    }
    ++steps_;
    return true;
}

std::optional<GameClock::Clock::time_point> GameClock::nextStep() const {
    if (stands() || !now_) {
        return std::nullopt;
    }
    const i64 per_ns = STEPS_PER_SECOND * speed_;
    return *now_ + std::chrono::nanoseconds{(std::max<i64>(STEP - rest_, 0) + per_ns - 1) / per_ns};
}

GameTime GameClock::time() const {
    return {
        .step = steps_,
        .progress = as<f64>(rest_) / as<f64>(STEP),
        .rate = stands() ? 0.0 : as<f64>(STEPS_PER_SECOND * speed_) / as<f64>(NORMAL_SPEED),
        .at = now_.value_or(Clock::time_point{}),
    };
}

void GameClock::restart() {
    const u64 steps = steps_;
    *this = {};
    steps_ = steps;
    rest_ = STEP;
}
}  // namespace mle
