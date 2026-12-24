#pragma once

#include <chrono>

#include "mle/utils/Utils.h"

namespace mle {
/// Measures time from its creation or the last reset().
class Stopwatch final {
  public:
    using Clock = std::chrono::steady_clock;

    void reset() { start_ = Clock::now(); }

    template <typename DurationT>
    [[nodiscard]] DurationT elapsed() const {
        return std::chrono::duration_cast<DurationT>(Clock::now() - start_);
    }

    [[nodiscard]] int elapsedSecInt() const { return as<int>(elapsed<std::chrono::seconds>().count()); }
    [[nodiscard]] f64 elapsedSec() const { return elapsed<std::chrono::duration<f64>>().count(); }
    [[nodiscard]] f32 elapsedSecFloat() const { return as<f32>(elapsedSec()); }
    [[nodiscard]] f32 elapsedMSFloat() const { return as<f32>(elapsedSec() * 1'000.0); }

  private:
    Clock::time_point start_ = Clock::now();
};
}  // namespace mle
