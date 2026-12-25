#include <chrono>
#include <cmath>
#include <optional>
#include <utility>

#include "TestUtils.h"
#include "mle/client/Client.h"
#include "mle/client/GameClock.h"
#include "mle/utils/RNG.h"

namespace {
using Nanoseconds = std::chrono::nanoseconds;

/// A game on a computer whose time the test makes.
class GameClockTest : public ::testing::Test {
  protected:
    GameClock clock_;
    GameClock::Clock::time_point now_{1h};
    i64 dropped_ = 0;

    GameClockTest() { clock_.advance(now_); }

    /// One turn of the main loop after this time. Returns how many steps have run.
    int turn(Nanoseconds elapsed) {
        now_ += elapsed;
        dropped_ += clock_.advance(now_);
        int steps = 0;
        while (clock_.next()) {
            ++steps;
        }
        return steps;
    }
    int turns(int count, Nanoseconds elapsed) {
        int steps = 0;
        for (int i = 0; i < count; ++i) {
            steps += turn(elapsed);
        }
        return steps;
    }
};
}  // namespace

TEST_F(GameClockTest, UnevenFramesGiveExactlyTheRightNumberOfSteps) {
    RNG rng{1};
    const auto start = now_;
    for (i64 i = 0, steps = 0; i < 1'000; ++i) {
        steps += turn(Nanoseconds{rng.rngi(0, 60'000'000)});
        ASSERT_EQ(steps, (now_ - start).count() * 60 / 1'000'000'000) << "frame " << i;
    }
    EXPECT_EQ(dropped_, 0);
}

TEST_F(GameClockTest, NoTimeIsLost) {
    // 1/60 s is no whole number of nanoseconds. After a million times this one, a clock that rounds would be a step off.
    EXPECT_EQ(turns(3'000'000, 16'666'667ns), 3'000'000);
    EXPECT_EQ(turns(1'000'000, 1ns), 0);
    EXPECT_NEAR(clock_.time().progress, (3'000'000 * 20e-9) + (1e6 * 60e-9), 1e-12);
}

TEST_F(GameClockTest, APauseTakesNoTime) {
    EXPECT_EQ(turn(25ms), 1);
    const auto before = clock_.time();
    clock_.pause();
    EXPECT_EQ(turns(100, 16ms), 0);
    EXPECT_EQ(clock_.time().rate, 0.0);
    EXPECT_EQ(clock_.time().step, before.step);
    EXPECT_EQ(clock_.time().progress, before.progress);
    EXPECT_FALSE(clock_.nextStep().has_value());

    clock_.resume();
    EXPECT_EQ(turn(8ms), 0) << "8.33 ms were over before the pause";
    EXPECT_EQ(turn(1ms), 1);
}

TEST_F(GameClockTest, StepsOneByOneInAPause) {
    clock_.step();
    EXPECT_EQ(turn(1ms), 0) << "only in a pause";
    clock_.pause();
    clock_.step();
    EXPECT_EQ(turn(16ms), 1);
    EXPECT_EQ(turn(16ms), 0);
    clock_.step();
    clock_.resume();
    EXPECT_EQ(turn(1ms), 0);
}

TEST_F(GameClockTest, APauseInAStepIsTheLastOne) {
    now_ += 50ms;
    clock_.advance(now_);
    ASSERT_TRUE(clock_.next());
    clock_.pause();
    EXPECT_FALSE(clock_.next());
    clock_.resume();
    EXPECT_EQ(turn(0ms), 2) << "The others come later";
}

TEST_F(GameClockTest, SpeedZeroInAStepMakesItTheLastOne) {
    now_ += 50ms;
    clock_.advance(now_);
    ASSERT_TRUE(clock_.next());
    clock_.setSpeed(0.0F);
    EXPECT_FALSE(clock_.next());
    clock_.setSpeed(1.0F);
    EXPECT_EQ(turn(0ms), 2) << "The others come later";
}

TEST_F(GameClockTest, SlowMotionHasFewerSteps) {
    for (const auto& [speed, steps] :
         {std::pair{0.5F, 300}, {0.3F, 180}, {0.0F, 0}, {-1.0F, 0}, {std::nanf(""), 0}, {2.0F, 1'200}, {1e9F, 2'400}, {1.0F, 600}}) {
        clock_.setSpeed(speed);
        EXPECT_EQ(turns(1'000, 10ms), steps) << speed;
    }
}

TEST_F(GameClockTest, AHitchIsNotCaughtUp) {
    EXPECT_EQ(turn(2s), 4);
    EXPECT_EQ(dropped_, 116);
    EXPECT_EQ(turns(60, 16'666'667ns), 60);
    EXPECT_EQ(dropped_, 116);
}

TEST_F(GameClockTest, AClockThatJumpsDoesNoHarm) {
    EXPECT_EQ(turn(-1h), 0);
    EXPECT_EQ(turn(17ms), 1);
    clock_.setSpeed(4.0F);
    EXPECT_EQ(turn(24h * 365 * 100), 4) << "The computer has slept for a long time";
    clock_.setSpeed(1.0F);
    EXPECT_EQ(turns(60, 16'666'667ns), 60);
}

TEST_F(GameClockTest, TellsWhenTheNextStepIsDue) {
    RNG rng{7};
    for (int i = 0; i < 1'000; ++i) {
        clock_.setSpeed(rng.rngf(0.01F, 4.0F));
        turn(Nanoseconds{rng.rngi(0, 40'000'000)});
        const auto due = clock_.nextStep().value_or(now_);
        ASSERT_EQ(turn(due - now_ - 1ns), 0) << i;
        ASSERT_EQ(turn(1ns), 1) << i;
    }
}

TEST_F(GameClockTest, ALayerBeginsWithAStep) {
    turn(20ms);
    const auto step = clock_.time().step;
    clock_.setSpeed(0.1F);
    clock_.pause();
    clock_.restart();
    EXPECT_EQ(turn(3s), 1) << "However long it took to start";
    EXPECT_EQ(turns(60, 16'666'667ns), 60);
    EXPECT_EQ(clock_.time().step, step + 61);
}

/// When the main loop turns again.
TEST(NextTurn, ComesWithTheStepThePictureOrAnEvent) {
    const Client::Clock::time_point start{1h};
    const auto ms = [&](Client::Clock::time_point time) { return std::chrono::duration<f64, std::milli>{time - start}.count(); };
    constexpr f64 NEAR = 1e-3;

    // Usually with the next step, which is due after 1/60 s or a little earlier.
    auto turn = Client::nextTurn(start, false, 60.0F, start + 16ms);
    EXPECT_NEAR(ms(turn.latest), 16.0, NEAR);
    EXPECT_NEAR(ms(turn.earliest), 16.0, NEAR);
    // Without a step, in slow motion and in a pause, after 1/60 s. On a fast screen an event can wake it up earlier.
    for (const auto step : {std::optional<Client::Clock::time_point>{}, std::optional{start + 100ms}}) {
        turn = Client::nextTurn(start, false, 144.0F, step);
        EXPECT_NEAR(ms(turn.latest), 1000.0 / 60.0, NEAR);
        EXPECT_NEAR(ms(turn.earliest), 1000.0 / 144.0, NEAR);
    }
    // With the next picture while something moves.
    EXPECT_NEAR(ms(Client::nextTurn(start, true, 144.0F, {}).latest), 1000.0 / 144.0, NEAR);
    EXPECT_NEAR(ms(Client::nextTurn(start, true, 144.0F, start + 5ms).latest), 5.0, NEAR);
    // Never more than 240 times per second, and not slower for a slow or unknown screen.
    EXPECT_NEAR(ms(Client::nextTurn(start, true, 500.0F, {}).latest), 1000.0 / 240.0, NEAR);
    EXPECT_NEAR(ms(Client::nextTurn(start, true, 30.0F, {}).latest), 1000.0 / 60.0, NEAR);
    EXPECT_NEAR(ms(Client::nextTurn(start, true, 0.0F, {}).latest), 1000.0 / 60.0, NEAR);
    // But a step is never late.
    turn = Client::nextTurn(start, true, 500.0F, start + 1ms);
    EXPECT_NEAR(ms(turn.latest), 1.0, NEAR);
    EXPECT_NEAR(ms(turn.earliest), 1.0, NEAR);
}
