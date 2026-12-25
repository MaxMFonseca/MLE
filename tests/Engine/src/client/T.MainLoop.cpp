#include <algorithm>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include "EngineTest.h"
#include "mle/client/Client.h"
#include "mle/core/Allocations.h"
#include "mle/core/Console.h"
#include "mle/core/Profiler.h"
#include "mle/input/Input.h"
#include "mle/render/PacketQueue.h"

using input::EventType;

namespace {
/// What a layer does is written in the test.
struct Script {
    std::function<void(const Step&)> simulate = [](const Step&) {};
    std::function<void(const FrameTime&)> update = [](const FrameTime&) {};
    std::function<void(FramePacket&)> draw = [](FramePacket&) {};
    bool pauses_game = false;
};

class ScriptedLayer final : public Layer {
  public:
    explicit ScriptedLayer(Script script) :
        script_(std::move(script)) {}

    Result start() override {
        context_ = Input::i().pushContext("ui");
        return Result::OK;
    }
    void simulate(const Step& step) override { script_.simulate(step); }
    void update(const FrameTime& time) override { script_.update(time); }
    void draw(FramePacket& packet) override { script_.draw(packet); }
    [[nodiscard]] bool pausesGame() const override { return script_.pauses_game; }

  private:
    Script script_;
    input::ContextHnd context_;
};

class MainLoop : public EngineTest {
  protected:
    static void open(Script script) { EngineTest::open(std::make_unique<ScriptedLayer>(std::move(script))); }
};
}  // namespace

TEST_F(MainLoop, AFrameIsAStepAnUpdateAndAPicture) {
    std::string order;
    f64 time = 0.0;
    open({
        .simulate =
            [&](const Step& step) {
                order += 's';
                time = step.time;
            },
        .update = [&](const FrameTime&) { order += 'u'; },
        .draw = [&](FramePacket&) { order += 'd'; },
    });
    frames(3);
    EXPECT_EQ(order, "sudsudsud");
    frames(597);
    EXPECT_EQ(order.size(), 1'800U);
    EXPECT_DOUBLE_EQ(time, 10.0);
}

/// Also in a frame that comes late: one of its three steps has the press, and update() has what all of them had together.
TEST_F(MainLoop, APressIsAnActionInTheSameFrame) {
    std::string pressed;
    const auto look = [&](std::string_view where) { pressed += Input::i().action("ui.accept").pressed() ? where : "-"; };
    open({.simulate = [&](const Step&) { look("s"); }, .update = [&](const FrameTime&) { look("u"); }});
    frames(1);
    input(EventType::PRESS, "enter");
    now_ += 2 * FRAME;
    frames(2);
    EXPECT_EQ(pressed, "--s--u--");
}

/// The world stands still under a menu, and hears of no key. The menu hears of them although no step runs.
TEST_F(MainLoop, AMenuPausesTheWorldBelow) {
    u64 steps = 0;
    int updates = 0;
    int pictures = 0;
    int presses = 0;
    open({
        .simulate =
            [&](const Step& step) {
                steps = step.number;
                presses += Input::i().action("ui.accept").pressed() ? 1 : 0;
            },
        .update = [&](const FrameTime&) { ++updates; },
        .draw = [&](FramePacket&) { ++pictures; },
    });
    frames(10);

    int menu_steps = 0;
    int menu_presses = 0;
    auto menu = std::make_unique<ScriptedLayer>(Script{
        .simulate = [&](const Step&) { ++menu_steps; },
        .update = [&](const FrameTime&) { menu_presses += Input::i().action("ui.accept").pressed() ? 1 : 0; },
        .pauses_game = true,
    });
    const Layer& menu_ref = *menu;
    Client::i().push(std::move(menu));
    frames(1);  // It is there at the end of it.
    EXPECT_EQ(steps, 11U);
    input(EventType::PRESS, "enter");
    frames(1);
    input(EventType::RELEASE, "enter");
    frames(19);
    EXPECT_EQ(steps, 11U);
    EXPECT_EQ(updates, 11);
    EXPECT_EQ(pictures, 31);
    EXPECT_EQ(presses, 0);
    EXPECT_EQ(menu_steps, 0);
    EXPECT_EQ(menu_presses, 1);

    Client::i().close(menu_ref);
    frames(1);
    EXPECT_EQ(steps, 11U);
    frames(5);
    EXPECT_EQ(steps, 16U) << "Nothing is caught up";
    EXPECT_EQ(updates, 16);
}

TEST_F(MainLoop, SlowMotionEndsWithTheLayer) {
    int steps = 0;
    int updates = 0;
    const Script count{.simulate = [&](const Step&) { ++steps; }, .update = [&](const FrameTime&) { ++updates; }};
    open(count);
    Client::i().clock().setSpeed(0.25F);
    frames(100);
    EXPECT_EQ(steps, 25);
    EXPECT_EQ(updates, 100);

    steps = 0;
    Client::i().clock().pause();
    open(count);
    frames(100);
    EXPECT_EQ(steps, 100);
}

TEST_F(MainLoop, AfterAHitchNothingJumpsAndTheProfilerKnowsWhatIsLost) {
    int steps = 0;
    f32 longest = 0.0F;
    open({.simulate = [&](const Step&) { ++steps; }, .update = [&](const FrameTime& time) { longest = std::max(longest, time.dt); }});
    frames(1);
    EXPECT_FLOAT_EQ(longest, 1.0F / 60.0F);
    steps = 0;
    now_ += 2s - FRAME;
    frames(1);
    EXPECT_EQ(steps, 4);
    EXPECT_EQ(longest, 0.25F);
    frames(1);
    const auto dropped = Profiler::i().history("game clock", "Dropped steps");
    ASSERT_EQ(dropped.size(), 1U);
    EXPECT_NEAR(dropped[0], 1'000.0F * 116 / 60, 0.1F);
}

/// In a frame that comes late there are several steps, and a replay still gives each of them the same events as before.
TEST_F(MainLoop, AReplayIsTheSameWhateverTheFramesAreLike) {
    std::string heard;
    const Script listen{.simulate = [&](const Step& step) {
        for (const auto* key : {"ui.left", "ui.right"}) {
            heard += Input::i().action(key).pressed() ? fmt::format("{}{} ", key, step.number) : "";
        }
    }};
    const auto play = [&](i64 late, std::initializer_list<const char*> keys) {
        for (const auto* key : keys) {
            input(EventType::PRESS, key);
            input(EventType::RELEASE, key);
            now_ += late * FRAME;
            frames(1);
        }
    };
    open(listen);
    ASSERT_EQ(Input::i().record("late"), Result::OK);
    frames(1);
    play(2, {"left", "right", "left"});
    play(0, {"right", "right"});
    ASSERT_EQ(Input::i().record(), Result::OK);
    const auto recorded = std::exchange(heard, {});
    EXPECT_FALSE(recorded.empty());

    open(listen);
    ASSERT_EQ(Input::i().replay("late"), Result::OK);
    for (int i = 0; i < 30; ++i) {
        now_ += (i % 4) * FRAME;
        frames(1);
    }
    EXPECT_FALSE(Input::i().replaying());
    EXPECT_EQ(heard, recorded);
}

/// It opens in a late frame, which has more than one step. In the replay each step has a frame of its own.
TEST_F(MainLoop, AReplayWithAPauseMenuIsTheSame) {
    std::string heard;
    const Layer* menu = nullptr;
    const Script world{.simulate = [&](const Step& step) {
        if (Input::i().action("ui.right").pressed()) {
            heard += fmt::format("{} ", step.number);
        }
        if (Input::i().action("ui.left").pressed()) {
            auto layer = std::make_unique<ScriptedLayer>(Script{
                .update =
                    [&](const FrameTime&) {
                        if (Input::i().action("ui.left").pressed()) {
                            Client::i().close(*menu);
                        }
                    },
                .pauses_game = true,
            });
            menu = layer.get();
            Client::i().push(std::move(layer));
        }
    }};
    open(world);
    ASSERT_EQ(Input::i().record("menu"), Result::OK);
    frames(1);
    for (const auto* key : {"left", "", "left", "", "right", "left", "left", "right", ""}) {
        if (*key != 0) {
            input(EventType::PRESS, key);
            input(EventType::RELEASE, key);
        }
        now_ += 2 * FRAME;
        frames(1);
    }
    ASSERT_EQ(Input::i().record(), Result::OK);
    const auto recorded = std::exchange(heard, {});
    EXPECT_FALSE(recorded.empty());

    open(world);
    ASSERT_EQ(Input::i().replay("menu"), Result::OK);
    for (int i = 0; i < 100 && Input::i().replaying(); ++i) {
        frames(1);
    }
    EXPECT_FALSE(Input::i().replaying());
    EXPECT_EQ(heard, recorded);
}

TEST_F(MainLoop, APictureIsBetweenTheLastTwoSteps) {
    open({});
    frames(1);
    const auto& packets = Renderer::i().packets_;
    EXPECT_EQ(packets.buffers_.at(packets.front_).alpha, 1.0F) << "A test sees what the last step has done";
    Client::i().clock().setSpeed(0.25F);
    frames(4);
    for (const f32 alpha : {0.5F, 0.75F, 1.0F, 0.25F}) {
        frames(1);
        EXPECT_NEAR(packets.buffers_.at(packets.front_).alpha, alpha, 0.01F);
    }
}

/// The first frame has one step, the second one three, and the last one none.
TEST_F(MainLoop, WhatIsSentToTheRenderThreadKnowsItsStep) {
    PacketQueue<std::string> queue;
    open({
        .simulate = [&](const Step& step) { queue.send(fmt::format("s{}", step.number)); },
        .update = [&](const FrameTime&) { queue.send("u"); },
    });
    std::string received;
    const u64 first = Client::i().clock().time().step + 1;
    for (const auto late : {0ns, 2 * FRAME, -FRAME}) {
        now_ += late;
        frames(1);
        threads::setCurrent(ThreadRole::RENDER, "main");
        queue.receive(Renderer::i().packets_.read(), [&](const std::string& text, u64 step) { received += fmt::format("{}@{} ", text, step - first); });
        threads::setCurrent(ThreadRole::MAIN, "main");
        received += "| ";
    }
    EXPECT_EQ(received, "s1@0 u@0 | s2@1 s3@2 s4@3 u@3 | u@3 | ");
}

/// It ignores for a while that nobody wants it.
TEST_F(MainLoop, CloseLayersWaitsForWhatStillLoads) {
    class SlowLayer final : public Layer {
      public:
        explicit SlowLayer(bool& gone) :
            gone_(gone) {}
        ~SlowLayer() override { gone_ = true; }

        Result load(Loading& loading) override {
            while (!loading.cancelled()) {
                std::this_thread::yield();
            }
            for (int i = 0; i < 10; ++i) {
                Jobs::i().wait(Jobs::i().run({.lane = JobLane::RENDER}, [] {}));
            }
            return Result::OK;
        }

      private:
        bool& gone_;
    };
    bool gone = false;
    Client::i().open(std::make_unique<SlowLayer>(gone));
    frames(1);
    closeLayers();
    EXPECT_TRUE(gone);
}

/// The client writes the time into the table C before every update, and no script can keep it from that.
TEST_F(MainLoop, NoScriptLocksTheTableOfTheClient) {
    auto& lua = Client::i().lua();
    std::ignore = lua.run("C.time = nil setmetatable(C, { __newindex = function() error('no') end })");
    lua.clearErrors();  // As soon as the UI runs, this is a mistake.
    frames(5);
    EXPECT_TRUE(lua.run("return C.time")->is<f64>());
    EXPECT_TRUE(lua.errors().empty());
}

TEST_F(MainLoop, NeedsNoMemoryForAFrame) {
    if (!COUNTS_ALLOCATIONS) {
        GTEST_SKIP() << "only debug builds count";
    }
    open({.draw = [numbers = std::vector<int>(1'000)](FramePacket& packet) { packet.reuse<std::vector<int>>() = numbers; }});
    Files::i().watch_->next = std::chrono::steady_clock::time_point::max();  // It starts a job now and then.
    EXPECT_EQ(Console::i().run("ui.check false"), Result::OK);               // Only for whoever makes the game, once per second.
    frames(200);
    u32 allocations = 0;
    for (int i = 0; i < 100; ++i) {
        const u32 before = threadAllocations();
        Client::i().turn(Client::Clock::time_point{1h} + i * 16ms);
        allocations += threadAllocations() - before;
        draw();
    }
    EXPECT_EQ(allocations, 0U);
    EXPECT_EQ(Console::i().run("ui.check true"), Result::OK);
}
