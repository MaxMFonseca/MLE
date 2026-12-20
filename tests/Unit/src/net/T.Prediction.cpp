#include <algorithm>
#include <map>
#include <queue>
#include <vector>

#include "TestUtils.h"
#include "mle/net/InputQueue.h"
#include "mle/net/Prediction.h"
#include "mle/net/Snapshots.h"
#include "mle/utils/RNG.h"

namespace {
struct Input {
    f32 x = 0.0F;
    bool jump = false;

    void merge(const Input& earlier) { jump = jump || earlier.jump; }
};
struct Walker {
    vec2f pos{0.0F};
    i32 jumps = 0;
};
constexpr f32 WALL = 3.0F;

void walk(Walker& walker, const Input& input) {
    walker.pos.x = std::min(walker.pos.x + (input.x * 0.1F), WALL);
    walker.jumps += input.jump ? 1 : 0;
}

/// Messages that arrive some steps later, and not all of them
template <typename T>
struct Pipe {
    std::multimap<int, T> on_its_way{};
    void send(int arrives, T message) { on_its_way.emplace(arrives, std::move(message)); }
    std::vector<T> take(int now) {
        std::vector<T> ret;
        while (!on_its_way.empty() && on_its_way.begin()->first <= now) {
            ret.push_back(std::move(on_its_way.begin()->second));
            on_its_way.erase(on_its_way.begin());
        }
        return ret;
    }
};
}  // namespace

TEST(Prediction, NobodySeesTheLine) {
    RNG rng{4};
    using Own = Prediction<Walker, Input>;
    Own own{&walk};
    Walker real;
    InputQueue<Input> queue;
    Pipe<std::vector<Own::Numbered>> up;
    Pipe<std::pair<u32, Walker>> down;
    const auto lost = [&] { return rng.rngf(0.0F, 1.0F) < 0.05F; };
    Input last;
    int jumps = 0;
    int uneven = 0;
    for (int now = 0; now < 3000; ++now) {
        const Input input{.x = now < 2900 ? std::sin(as<f32>(now) * 0.02F) : 0.0F, .jump = now % 100 == 0};
        jumps += input.jump ? 1 : 0;
        const vec2f before = own.pos();
        own.step(input);
        const f32 way = own.pos().x - before.x;
        EXPECT_GE(way * input.x, -0.0005F) << now;  // It never goes back,
        EXPECT_LE(std::abs(way), 0.17F) << now;     // and hardly ever faster,
        uneven += std::abs(way) > 0.1005F ? 1 : 0;
        EXPECT_EQ(own.state().jumps, jumps) << now;  // A press counts at once, and only once.
        if (!lost()) {
            const auto& waiting = own.waiting();
            up.send(now + as<int>(rng.rngi(2, 5)), {waiting.end() - std::min<i64>(4, as<i64>(waiting.size())), waiting.end()});
        }
        for (const auto& message : up.take(now)) {
            std::ranges::for_each(message, [&](const auto& one) { queue.add(one.number, one.input); });
        }
        if (now > 10) {
            last = queue.next().value_or(Input{.x = last.x});
            walk(real, last);
        }
        if (now % 2 == 0 && !lost()) {
            down.send(now + as<int>(rng.rngi(2, 5)), {queue.last(), real});
        }
        for (const auto& [number, state] : down.take(now)) {
            own.confirm(number, state);
        }
    }
    EXPECT_LT(uneven, 20);
    EXPECT_EQ(real.jumps, jumps);
    EXPECT_NEAR(own.pos().x, real.pos.x, 0.001F);
}

TEST(Prediction, AWrongGuessFadesAndAFarOneJumps) {
    Prediction<Walker, Input> own{&walk};
    own.step({.x = 1.0F});
    const u32 number = own.step({.x = 1.0F});
    own.step({.x = 0.0F});
    own.confirm(number, {.pos = {0.6F, 0.0F}});  // Something has pushed it.
    EXPECT_NEAR(own.state().pos.x, 0.6F, 0.0001F);
    EXPECT_NEAR(own.pos().x, 0.2F, 0.0001F);  // Not at once
    for (int i = 0; i < 6; ++i) {
        own.step({});
    }
    EXPECT_NEAR(own.pos().x, 0.6F, 0.04F);
    own.confirm(number + 1, {.pos = {-9.0F, 5.0F}});
    EXPECT_EQ(own.pos(), vec2f(-9.0F, 5.0F));

    own.confirm(number, {.pos = {1.0F, 1.0F}});  // An old message
    own.confirm(100, {.pos = {1.0F, 1.0F}});     // And one that cannot be
    EXPECT_EQ(own.state().pos, vec2f(-9.0F, 5.0F));
}

TEST(InputQueue, NobodyGetsFaster) {
    InputQueue<Input> queue;
    int taken = 0;
    for (u32 i = 1; i <= 6000; ++i) {
        queue.add(i, {.x = 1.0F, .jump = i % 100 == 0});
        if (i % 10 == 0) {  // Ten times as many as there are steps
            taken += queue.next() ? 1 : 0;
        }
    }
    EXPECT_EQ(taken, 600);
    EXPECT_GT(queue.last(), 5960);  // And what it does is still new.
    queue.add(5, {});
    queue.add(queue.last(), {});
    EXPECT_LE(queue.waiting_.size(), 30);
}

TEST(InputQueue, AClockThatIsALittleFastMakesNothingLate) {
    for (const f64 speed : {0.99, 1.0, 1.01}) {
        InputQueue<Input> queue;
        f64 client = 0.0;
        u32 number = 0;
        int empty = 0;
        int jumps = 0;
        for (int i = 0; i < 60 * 300; ++i) {
            for (client += speed; as<f64>(number) < client;) {
                ++number;
                queue.add(number, {.jump = number % 50 == 0});
            }
            const auto input = queue.next();
            empty += input ? 0 : 1;
            jumps += input && input->jump ? 1 : 0;
            ASSERT_LT(queue.waiting_.size(), 6) << speed << " " << i;
        }
        EXPECT_LE(empty, speed < 1.0 ? 200 : 2) << speed;
        EXPECT_NEAR(jumps, as<f64>(number) / 50.0, 1.5) << speed;  // What was pressed is never lost.
    }
}

TEST(Snapshots, FindsTheTwoAround) {
    Snapshots<f32> all;
    EXPECT_FALSE(all.at(100.0).has_value());
    all.add(14, 1.4F);
    all.add(10, 1.0F);
    all.add(12, 1.2F);
    all.add(12, 9.0F);  // Twice
    EXPECT_FALSE(all.at(9.5).has_value());
    const auto value = [&](f64 step) {
        const auto two = all.at(step);
        return two ? std::lerp(*two->from, *two->to, two->t) : -1.0F;
    };
    EXPECT_NEAR(value(10.0), 1.0F, 1e-6);
    EXPECT_NEAR(value(11.0), 1.1F, 1e-6);
    EXPECT_NEAR(value(13.5), 1.35F, 1e-6);
    EXPECT_NEAR(value(20.0), 1.4F, 1e-6);  // Nothing newer: it stands.
    EXPECT_EQ(all.newest(), 14);
    for (u64 i = 0; i < 1000; ++i) {
        all.add(20 + i, 0.0F);
    }
    EXPECT_LE(all.all_.size(), 64);
}

TEST(Snapshots, TheClockGoesEvenly) {
    struct Case {
        int every;
        int least;
        int most;
        f32 loss;
        f64 behind;  // At most, steps
    };
    for (const Case c : {Case{1, 0, 0, 0.0F, 7}, Case{2, 3, 6, 0.05F, 16}, Case{2, 6, 18, 0.1F, 40}}) {
        RNG rng{8};
        SnapshotClock clock;
        Pipe<u64> down;
        u64 newest = 0;
        int stands = 0;
        f64 before = 0.0;
        for (int now = 1000; now < 6000; ++now) {
            if (now % c.every == 0 && rng.rngf(0.0F, 1.0F) >= c.loss) {
                down.send(now + as<int>(rng.rngi(c.least, c.most)), as<u64>(now));
            }
            for (const u64 step : down.take(now)) {
                clock.hear(step);
                newest = std::max(newest, step);
            }
            clock.advance();
            if (now > 1600) {
                const f64 way = clock.step() - before;
                stands += way < 0.85 ? 1 : 0;
                EXPECT_LE(way, 1.11);
                EXPECT_GE(way, 0.0);
                EXPECT_LE(clock.step(), as<f64>(newest));
                EXPECT_LT(as<f64>(now) - clock.step(), c.behind);
            }
            before = clock.step();
        }
        EXPECT_LT(stands, 30) << c.most;  // Of 4400
    }

    // One pause of half a second, of the server and of the client. Soon after that all is as before.
    for (const bool is_server : {true, false}) {
        SnapshotClock clock;
        Pipe<u64> down;
        u64 step = 1000;
        for (int now = 0; now < 500; ++now) {
            const bool is_paused = now >= 200 && now < 230;
            if (!is_server || !is_paused) {
                down.send(now + 3, ++step);
            }
            if (is_server || !is_paused) {
                std::ranges::for_each(down.take(now), [&](u64 heard) { clock.hear(heard); });
                clock.advance();
            }
            if ((now > 100 && now < 200) || now > 350) {
                EXPECT_NEAR(as<f64>(step) - clock.step(), 9.0, 2.5) << is_server << " " << now;
            }
        }
    }

    SnapshotClock local{0.0F};  // The server is in this program.
    for (u64 step = 5; step < 500; ++step) {
        local.hear(step);
        local.advance();
        EXPECT_NEAR(local.step(), as<f64>(step), 1e-6);
    }
}
