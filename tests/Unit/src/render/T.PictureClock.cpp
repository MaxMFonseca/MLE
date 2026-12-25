#include <algorithm>
#include <chrono>
#include <cmath>
#include <deque>
#include <functional>
#include <numeric>
#include <utility>
#include <vector>

#include "TestUtils.h"
#include "mle/client/GameClock.h"
#include "mle/render/PictureClock.h"
#include "mle/utils/RNG.h"

namespace {
using Clock = GameClock::Clock;
using Nanoseconds = std::chrono::nanoseconds;

f64 ms(Clock::duration time) {
    return std::chrono::duration<f64, std::milli>{time}.count();
}

/// The main thread and the render thread of a computer whose time the test makes. The main thread begins a turn when a step is due, but after 1/60 s
/// at the latest, and hands over its packet a while later.
class Screen final {
  public:
    struct Picture {
        Clock::time_point time;
        GameTime game;    // Of the packet
        f64 shown = 0.0;  // In steps
        f32 alpha = 0.0F;
    };

    GameClock game;
    std::function<Nanoseconds()> work = [] { return 4ms; };   // From the beginning of a turn until its packet is there
    std::function<Nanoseconds()> sleep = [] { return 0ms; };  // Longer than planned
    Nanoseconds turn_length = 16'666'667ns;                   // At most
    bool stepped = false;                                     // In this turn

    /// The next pictures of the screen, one after each interval.
    std::vector<Picture> pictures(int count, const std::function<Nanoseconds()>& interval) {
        std::vector<Picture> ret;
        for (int i = 0; i < count; ++i) {
            now_ += interval();
            while (turn_ <= now_) {
                turn();
            }
            while (packets_.size() > 1 && packets_[1].published <= now_) {
                packets_.pop_front();
            }
            const auto& [time, published, length] = packets_.front();
            const f32 alpha = pictures_.alpha(time, length, now_);
            ret.push_back({.time = now_, .game = time, .shown = as<f64>(time.step) - 1.0 + as<f64>(alpha), .alpha = alpha});
        }
        return ret;
    }

  private:
    struct Packet {
        GameTime time;
        Clock::time_point published;
        Clock::duration length;
    };

    void turn() {
        game.advance(turn_);
        stepped = false;
        while (game.next()) {
            stepped = true;
        }
        const auto published = turn_ + work();
        packets_.push_back({.time = game.time(), .published = published, .length = length_.next(game.time(), published)});
        turn_ = std::max(std::min(game.nextStep().value_or(Clock::time_point::max()), turn_ + turn_length), published) + sleep();
    }

    StepLength length_;
    PictureClock pictures_;
    std::deque<Packet> packets_{{}};
    Clock::time_point turn_{1h};
    Clock::time_point now_{1h};
};

/// How much a thing that moves at a constant speed is off the place where it should be, in milliseconds of its way.
struct Error {
    f64 average = 0.0;
    f64 largest = 0.0;
};
Error errorOf(const std::vector<Screen::Picture>& pictures, f64 steps_per_second) {
    std::vector<f64> late;
    late.reserve(pictures.size());
    for (const auto& picture : pictures) {
        late.push_back(ms(picture.time - pictures.front().time) - (picture.shown * 1'000.0 / steps_per_second));
    }
    const f64 middle = std::reduce(late.begin(), late.end()) / as<f64>(late.size());
    Error ret;
    for (const f64 value : late) {
        ret.average += std::abs(value - middle) / as<f64>(late.size());
        ret.largest = std::max(ret.largest, std::abs(value - middle));
    }
    return ret;
}
}  // namespace

TEST(PictureClock, ThingsMoveEvenlyOnEveryScreen) {
    for (const f64 rate : {30.0, 59.94, 75.0, 144.0, 240.0}) {
        for (const f32 speed : {1.0F, 0.25F}) {
            const auto interval = [&] { return Nanoseconds{as<i64>(1e9 / rate)}; };
            Screen steady;
            steady.game.setSpeed(speed);
            steady.pictures(500, interval);
            EXPECT_LT(errorOf(steady.pictures(1'000, interval), as<f64>(60.0F * speed)).largest, 0.01) << rate << " Hz, speed " << speed;

            // Some turns take longer than others, and the system wakes nobody up at the right time.
            RNG rng{3};
            Screen uneven;
            uneven.game.setSpeed(speed);
            uneven.work = [&] { return Nanoseconds{rng.rngi(2'000'000, 6'000'000)}; };
            uneven.sleep = [&] { return Nanoseconds{rng.rngi(0, 100'000)}; };
            uneven.pictures(500, interval);
            EXPECT_LT(errorOf(uneven.pictures(1'000, interval), as<f64>(60.0F * speed)).average, 0.5) << rate << " Hz, speed " << speed;
        }
    }
}

/// Whatever happens to the game: pauses, slow motion, hitches, single steps.
TEST(PictureClock, NeverGoesBackAndStandsStillInAPause) {
    for (u64 seed = 1; seed <= 100; ++seed) {
        RNG rng{seed};
        Screen screen;
        screen.work = [&] { return Nanoseconds{rng.rngi(100'000, rng.rngu(0, 50) == 0 ? 2'000'000'000 : 8'000'000)}; };
        screen.sleep = [&] { return Nanoseconds{rng.rngi(0, 1'000'000)}; };
        Screen::Picture last{};
        for (int part = 0; part < 50; ++part) {
            switch (rng.rngu(0, 4)) {
                case 0:
                    screen.game.pause();
                    break;
                case 1:
                    screen.game.step();
                    break;
                case 2:
                    screen.game.setSpeed(rng.rngf(0.0F, 4.0F));
                    break;
                case 3:
                    screen.game.restart();
                    break;
                default:
                    screen.game.resume();
                    break;
            }
            const i64 longest = rng.rngi(1, 40'000'000);
            for (const auto& picture : screen.pictures(20, [&] { return Nanoseconds{rng.rngi(0, longest)}; })) {
                ASSERT_GE(picture.shown, last.shown) << "seed " << seed;
                ASSERT_GE(picture.alpha, 0.0F) << "seed " << seed;
                ASSERT_LE(picture.alpha, 1.0F) << "seed " << seed;
                const auto& game = picture.game;
                if (game.rate == 0.0 && last.game.rate == 0.0 && game.step == last.game.step && game.progress == last.game.progress) {
                    ASSERT_EQ(picture.shown, last.shown) << "seed " << seed;
                }
                last = picture;
            }
        }
    }
}

/// A slow turn is no reason to be late in all those after it.
TEST(PictureClock, ForgetsAHitch) {
    Screen screen;
    const auto interval = [] { return Nanoseconds{as<i64>(1e9 / 144)}; };
    screen.pictures(500, interval);
    screen.work = [] { return 1s; };
    screen.pictures(144, interval);
    screen.work = [] { return 4ms; };
    screen.pictures(30, interval);
    EXPECT_LT(errorOf(screen.pictures(144, interval), 60.0).largest, 1.0);
}

/// While something moves there are turns without a step, and those are done much sooner than the others.
TEST(PictureClock, TurnsWithoutAStepDoNotMakeItUneven) {
    for (const f64 rate : {75.0, 144.0, 240.0}) {
        const auto interval = [&] { return Nanoseconds{as<i64>(1e9 / rate)}; };
        Screen screen;
        screen.turn_length = interval();
        screen.work = [&] { return screen.stepped ? 5'000'000ns : 500'000ns; };
        screen.pictures(500, interval);
        EXPECT_LT(errorOf(screen.pictures(1'000, interval), 60.0).largest, 0.5) << rate << " Hz";
    }
}
