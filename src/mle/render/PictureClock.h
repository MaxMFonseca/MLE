#pragma once

#include "mle/client/GameClock.h"
#include "mle/utils/Utils.h"

namespace mle {
/// How long the main thread needs from a step until the packet with it is there. Later packets with the same step come sooner, so they do not count, but
/// all of them say it: the render thread does not see each one. Main thread only.
class StepLength final {
  public:
    using Clock = GameClock::Clock;

    /// For the packet with this time, which is handed over now.
    Clock::duration next(const GameTime& time, Clock::time_point now);

  private:
    u64 step_ = 0;
    Clock::duration length_{};
};

/// How far a picture is between the last two steps of the game, so that things move evenly on a screen of any speed, also in slow motion. The game is
/// shown one step late, because nobody knows the next one. This class never looks at a clock itself. Render thread only.
class PictureClock final {
  public:
    using Clock = GameClock::Clock;

    /// 0 is the step before `time.step`, 1 is that step. `length` is what StepLength says about the packet with this time. What the player sees never goes
    /// back, and stands still when the game does.
    f32 alpha(const GameTime& time, Clock::duration length, Clock::time_point now);

  private:
    f64 shown_ = 0.0;    // In steps
    f64 seconds_ = 0.0;  // From a step until its packet is there, on average
    u64 step_ = 0;
};
}  // namespace mle
