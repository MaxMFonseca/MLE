#pragma once

#include <chrono>
#include <optional>

#include "mle/utils/Utils.h"

namespace mle {
/// One step of the simulation.
struct Step {
    u64 number = 0;  ///< From 1, for each layer or server.
    f32 dt = 0.0F;   ///< Seconds, always 1/60.
    f64 time = 0.0;  ///< Seconds of all steps until now, with this one.
};

/// Where the game was at one moment. The render thread knows from it how far a picture is between the last two steps.
struct GameTime {
    u64 step = 0;        ///< The last one that has run. It counts on from layer to layer.
    f64 progress = 0.0;  ///< How much of the time until the next one was over, 0 to 1. More when steps are late.
    f64 rate = 0.0;      ///< Steps per second. 0 while the game stands still.
    std::chrono::steady_clock::time_point at{};
};

/// Turns real time into steps of the simulation. A step is always 1/60 s of the game: when the game is slow there are fewer steps, never shorter ones,
/// so the same input always gives the same result. This class never looks at a clock itself. Main thread only.
///
/// Client::i().clock().setSpeed(0.3F);  // Slow motion
class GameClock final {
  public:
    using Clock = std::chrono::steady_clock;

    static constexpr i64 STEPS_PER_SECOND = 60;
    static constexpr f32 STEP_SECONDS = 1.0F / 60.0F;
    /// After a hitch. The rest of the lost time is dropped, or a slow computer would never get out of it.
    static constexpr i64 MAX_CATCH_UP = 4;

    /// The step with this number, from 1
    [[nodiscard]] static constexpr Step makeStep(u64 number) {
        return {.number = number, .dt = STEP_SECONDS, .time = as<f64>(number) / as<f64>(STEPS_PER_SECOND)};
    }

    /// 1 is normal, 0 stands still and 4 is the fastest. Counts in thousandths.
    void setSpeed(f32 speed);
    void pause() { paused_ = true; }
    void resume();
    /// One step while it is paused, to look at something closely.
    void step() { single_step_ = paused_; }
    /// No step comes by itself, because of pause(), speed 0 or a layer that pauses the game.
    [[nodiscard]] bool stands() const { return paused_ || held_ || speed_ == 0; }

    // For the main loop

    /// Real time goes on. The first call only starts the clock. Returns how many steps are dropped.
    i64 advance(Clock::time_point now);
    /// True for each step that has to run now.
    [[nodiscard]] bool next();
    /// When the next step is due. Nothing when the game stands still.
    [[nodiscard]] std::optional<Clock::time_point> nextStep() const;
    [[nodiscard]] GameTime time() const;
    /// A layer that is open pauses the game.
    void hold(bool held) { held_ = held; }
    /// For a new layer: normal speed, and its first step is due however long it took to start.
    void restart();

  private:
    // Time is counted in units in which one step and one nanosecond at every speed are whole numbers. So nothing is ever rounded.
    static constexpr i64 NORMAL_SPEED = 1'000;
    static constexpr i64 STEP = 1'000'000'000 * NORMAL_SPEED;

    i64 speed_ = NORMAL_SPEED;
    i64 rest_ = 0;  // Not yet used for a step
    u64 steps_ = 0;
    std::optional<Clock::time_point> now_;
    bool paused_ = false;
    bool held_ = false;
    bool single_step_ = false;
};
}  // namespace mle
