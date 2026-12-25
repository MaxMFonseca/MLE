#include <algorithm>
#include <functional>
#include <memory>
#include <semaphore>
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#include "TestUtils.h"
#include "mle/client/Layers.h"
#include "mle/render/FramePacket.h"

namespace {
/// What a layer does besides writing down that it was called.
struct Script {
    std::function<Result(Loading&)> load{};
    std::function<Result()> start{};
    std::function<void()> stop{};
    std::function<void()> simulate{};
    std::function<void()> destroy{};
    bool pauses_game = false;
    bool may_close = true;
};

class LayersTest;

class TestLayer final : public Layer {
  public:
    TestLayer(LayersTest& test, std::string name, Script script) :
        test_(test),
        name_(std::move(name)),
        script_(std::move(script)) {}
    ~TestLayer() override;

    Result load(Loading& loading) override { return script_.load ? script_.load(loading) : Result::OK; }
    Result start() override;
    void stop() override;
    void simulate(const Step& step) override;
    void update(const FrameTime& time) override;
    void draw(FramePacket& packet) override;
    [[nodiscard]] bool pausesGame() const override { return script_.pauses_game; }
    bool mayClose() override;
    void reload(const std::vector<std::string>& files) override;
    void failed(const std::string& message) override;

  private:
    LayersTest& test_;
    std::string name_;
    Script script_;
};

/// The part of the main loop that has to do with layers. The render thread always has the last packet but `behind_`.
class LayersTest : public ::testing::Test {
  protected:
    friend class TestLayer;

    ServiceScope<Jobs> jobs_{Jobs::CI{.workers = 2}};
    std::string log_;
    u64 packet_ = 0;
    u64 behind_ = 0;
    Layers layers_{[this] { log("(new)"); }};

    void TearDown() override {
        layers_.end();
        layers_.clear();
    }

    void log(const std::string& text) { log_ += (log_.empty() ? "" : " ") + text; }
    std::string takeLog() { return std::exchange(log_, {}); }

    std::unique_ptr<Layer> make(const std::string& name, Script script = {}) { return std::make_unique<TestLayer>(*this, name, std::move(script)); }
    void open(const std::string& name, Script script = {}) { layers_.open(make(name, std::move(script)), nullptr); }

    void turn() {
        layers_.simulate();
        layers_.update({});
        FramePacket packet;
        packet.number = ++packet_;
        layers_.draw(packet);
        change();
    }
    void change() { layers_.change(packet_ - std::min(behind_, packet_)); }
    /// The next change() has the layer that loads now.
    void waitForLoad() { Jobs::i().wait(layers_.loading_->job); }
    /// Opens it and lets the ones before it go. Then the log is empty.
    void show(const std::string& name, Script script = {}) {
        open(name, std::move(script));
        change();
        if (layers_.loading_) {
            waitForLoad();
            change();
        }
        turn();
        change();
        takeLog();
    }
};

TestLayer::~TestLayer() {
    test_.log("~" + name_);
    if (script_.destroy) {
        script_.destroy();
    }
}
Result TestLayer::start() {
    test_.log(name_ + ".start");
    return script_.start ? script_.start() : Result::OK;
}
void TestLayer::stop() {
    test_.log(name_ + ".stop");
    if (script_.stop) {
        script_.stop();
    }
}
void TestLayer::simulate(const Step& step) {
    test_.log(fmt::format("{}.{}", name_, step.number));
    if (script_.simulate) {
        script_.simulate();
    }
}
void TestLayer::update(const FrameTime& /*time*/) {
    test_.log(name_ + ".update");
}
void TestLayer::draw(FramePacket& /*packet*/) {
    test_.log(name_ + ".draw");
}
bool TestLayer::mayClose() {
    test_.log(name_ + ".close?");
    return script_.may_close;
}
void TestLayer::reload(const std::vector<std::string>& files) {
    test_.log(fmt::format("{}.reload({})", name_, fmt::join(files, ", ")));
}
void TestLayer::failed(const std::string& message) {
    test_.log(fmt::format("{}: {}", name_, message));
}

/// A load() that waits for the test.
class Gate final {
  public:
    void open() { semaphore_.release(); }
    Result pass() {
        EXPECT_TRUE(semaphore_.try_acquire_for(20s)) << "nobody opened the gate";
        return Result::OK;
    }

  private:
    std::binary_semaphore semaphore_{0};
};

/// A load() that ends when nobody wants it any more.
Result waitForCancel(const Loading& loading) {
    while (!loading.cancelled()) {
        std::this_thread::yield();
    }
    return Result::CANCELLED;
}
}  // namespace

TEST_F(LayersTest, ANewScreenComesWhenItIsLoaded) {
    show("menu");
    Gate gate;
    open("world", {.load = [&](Loading&) { return gate.pass(); }});
    change();
    turn();
    EXPECT_EQ(takeLog(), "menu.2 menu.update menu.draw") << "The menu goes on until the world is ready";
    gate.open();
    waitForLoad();
    turn();
    EXPECT_EQ(takeLog(), "menu.3 menu.update menu.draw menu.stop (new) world.start");
    turn();
    EXPECT_EQ(takeLog(), "world.1 world.update world.draw ~menu");
}

TEST_F(LayersTest, ALoadingScreenCoversEverythingAndShowsTheProgress) {
    show("menu");
    Gate step;
    Gate gate;
    layers_.open(make("world", {.load =
                                    [&](Loading& loading) {
                                        loading.step("Forest", 0.4F);
                                        step.open();
                                        return gate.pass();
                                    }}),
                 make("screen"));
    EXPECT_EQ(layers_.loading(), nullptr);
    change();
    std::ignore = step.pass();
    ASSERT_NE(layers_.loading(), nullptr);
    EXPECT_EQ(layers_.loading()->text(), "Forest");
    EXPECT_EQ(layers_.loading()->progress(), 0.4F);
    turn();
    EXPECT_EQ(takeLog(), "screen.start screen.1 screen.update screen.draw");
    gate.open();
    waitForLoad();
    change();
    EXPECT_EQ(takeLog(), "screen.stop menu.stop (new) world.start");
    EXPECT_EQ(layers_.loading(), nullptr);
    turn();
    EXPECT_EQ(takeLog(), "world.1 world.update world.draw ~screen ~menu");
}

TEST_F(LayersTest, WhenLoadingFailsTheOldScreenGoesOn) {
    show("menu");
    layers_.open(make("world", {.load =
                                    [](Loading& loading) {
                                        loading.step("Forest", 0.4F);
                                        return Result::NOT_FOUND;
                                    }}),
                 make("screen"));
    change();
    waitForLoad();
    turn();
    EXPECT_EQ(takeLog(), "screen.start screen.1 screen.update screen.draw screen.stop menu: Loading failed at \"Forest\": NOT_FOUND ~world");
    turn();
    EXPECT_EQ(takeLog(), "menu.2 menu.update menu.draw ~screen");
}

/// A tip that a loading screen shows is neither for the menu below nor for the world that comes.
TEST_F(LayersTest, WhatALoadingScreenPushesLiesOnIt) {
    const auto load = [&](Result res) {
        Gate gate;
        const Layer* hint = nullptr;
        layers_.open(make("world", {.load =
                                        [&](Loading&) {
                                            std::ignore = gate.pass();
                                            return res;
                                        }}),
                     make("screen", {.start =
                                         [&] {
                                             layers_.push(make("tip"));
                                             auto layer = make("hint");
                                             hint = layer.get();
                                             layers_.push(std::move(layer));
                                             return Result::OK;
                                         },
                                     .stop = [&] { layers_.push(make("late")); }}));
        change();
        turn();
        layers_.close(*hint);
        turn();
        turn();
        gate.open();
        waitForLoad();
        change();
        return takeLog();
    };
    const std::string shown =
        "screen.start screen.1 screen.update screen.draw tip.start hint.start "
        "screen.2 tip.1 hint.1 screen.update tip.update hint.update screen.draw tip.draw hint.draw hint.stop "
        "screen.3 tip.2 screen.update tip.update screen.draw tip.draw ~hint tip.stop screen.stop ";
    EXPECT_EQ(load(Result::NOT_FOUND), shown + "~late ~world");
    EXPECT_EQ(layers_.error(), "Loading failed: NOT_FOUND");
    turn();
    show("menu");
    EXPECT_EQ(load(Result::NOT_FOUND), shown + "~late menu: Loading failed: NOT_FOUND ~world");
    turn();
    EXPECT_EQ(takeLog(), "menu.2 menu.update menu.draw ~tip ~screen");
    EXPECT_EQ(load(Result::OK), shown + "~late menu.stop (new) world.start");
    turn();
    EXPECT_EQ(takeLog(), "world.1 world.update world.draw ~tip ~screen ~menu");
}

/// There is nothing yet that it could lie on.
TEST_F(LayersTest, WhatIsPushedBeforeTheFirstScreenIsNotShown) {
    open("world", {.load = [](Loading&) { return Result::NOT_FOUND; }});
    layers_.push(make("hint"));
    change();
    waitForLoad();
    change();
    EXPECT_EQ(layers_.error(), "Loading failed: NOT_FOUND");
    show("menu");
    turn();
    EXPECT_EQ(takeLog(), "menu.2 menu.update menu.draw");
}

/// load() may have read them before.
TEST_F(LayersTest, FilesThatChangeWhileItLoadsAreNewForTheNextOne) {
    show("menu");
    Gate gate;
    layers_.open(make("world", {.load = [&](Loading&) { return gate.pass(); }}), make("screen"));
    change();
    layers_.reload({"a.lua"});
    layers_.reload({"b.lua", "c.lua"});
    gate.open();
    waitForLoad();
    change();
    EXPECT_EQ(takeLog(),
              "screen.start menu.reload(a.lua) screen.reload(a.lua) menu.reload(b.lua, c.lua) screen.reload(b.lua, c.lua) "
              "screen.stop menu.stop (new) world.start world.reload(a.lua, b.lua, c.lua)");
}

TEST_F(LayersTest, WhenTheNextOneCannotStartTheOldOneStartsAgain) {
    show("menu");
    layers_.push(make("settings"));
    change();
    takeLog();
    open("world", {.start = [] { return Result::UNSUPPORTED; }});
    change();
    waitForLoad();
    change();
    EXPECT_EQ(takeLog(), "settings.stop menu.stop (new) world.start (new) menu.start menu: The next layer cannot start: UNSUPPORTED");
    turn();
    EXPECT_EQ(takeLog(), "menu.2 menu.update menu.draw ~world ~settings") << "Whoever still wants the settings pushes them again";
}

/// There is only ever the one of the screen that is shown, however often it starts.
TEST_F(LayersTest, AHudComesAndGoesWithTheStartOfItsScreen) {
    const auto with_hud = [&](const std::string& name, Result res) {
        return Script{.start = [this, name, res] {
            layers_.push(make("hud of " + name));
            return res;
        }};
    };
    show("world", with_hud("world", Result::OK));
    open("cave", with_hud("cave", Result::NOK));
    change();
    waitForLoad();
    change();
    EXPECT_EQ(takeLog(), "hud of world.stop world.stop (new) cave.start (new) world.start world: The next layer cannot start: NOK");
    turn();
    EXPECT_EQ(takeLog(), "world.2 world.update world.draw ~hud of cave ~cave ~hud of world hud of world.start");
    turn();
    EXPECT_EQ(takeLog(), "world.3 hud of world.1 world.update hud of world.update world.draw hud of world.draw");
}

TEST_F(LayersTest, WithoutAnyScreenThereIsAnError) {
    const auto open_and_wait = [&](Result load, Result start) {
        open("menu", {.load = [=](Loading&) { return load; }, .start = [=] { return start; }});
        EXPECT_EQ(layers_.error(), "") << "It is only about the last one";
        change();
        waitForLoad();
        change();
        return layers_.error();
    };
    EXPECT_EQ(open_and_wait(Result::NOT_FOUND, Result::OK), "Loading failed: NOT_FOUND");
    EXPECT_EQ(open_and_wait(Result::CANCELLED, Result::OK), "Loading failed: CANCELLED");
    EXPECT_EQ(open_and_wait(Result::OK, Result::NOT_FOUND), "The next layer cannot start: NOT_FOUND");
    EXPECT_EQ(open_and_wait(Result::OK, Result::OK), "");
}

TEST_F(LayersTest, AnErrorDoesNotEndTheGameWhileAnotherScreenIsOnItsWay) {
    open("world", {.start = [&] {
             open("menu");
             return Result::NOT_FOUND;
         }});
    layers_.push(make("hint", {.start = [] { return Result::NOK; }}));
    change();
    EXPECT_EQ(layers_.error(), "") << "The world still loads";
    waitForLoad();
    change();
    EXPECT_EQ(layers_.error(), "") << "The menu comes next";
    change();
    waitForLoad();
    change();
    EXPECT_TRUE(log_.ends_with("menu.start")) << log_;
}

TEST_F(LayersTest, WhenNothingCanStartTheGameEnds) {
    int starts = 0;
    show("menu", {.start = [&] { return ++starts == 1 ? Result::OK : Result::NOK; }});
    layers_.push(make("settings"));
    change();
    takeLog();
    open("world", {.start = [] { return Result::NOK; }});
    change();
    waitForLoad();
    change();
    EXPECT_EQ(takeLog(), "settings.stop menu.stop (new) world.start (new) menu.start");
    EXPECT_NE(layers_.error(), "");
    turn();
    EXPECT_EQ(takeLog(), "~world ~settings ~menu");
}

TEST_F(LayersTest, TheLastOneWins) {
    show("menu", {.simulate = [&] {
             if (packet_ == 1) {
                 open("a");
                 open("b");
             }
         }});
    turn();
    EXPECT_EQ(takeLog(), "menu.2 ~a menu.update menu.draw") << "it has never loaded";
    waitForLoad();
    change();
    EXPECT_EQ(takeLog(), "menu.stop (new) b.start");
}

TEST_F(LayersTest, OpeningAnotherOneCancelsTheOneThatLoads) {
    show("menu");
    layers_.open(make("a", {.load = [](Loading& loading) { return waitForCancel(loading); }}), make("screen a"));
    change();
    layers_.open(make("b", {.load = [](Loading& loading) { return waitForCancel(loading); }}), make("screen b"));
    change();
    EXPECT_EQ(takeLog(), "screen a.start screen a.stop screen b.start");
    open("c");
    change();
    waitForLoad();
    while (!layers_.cancelled_.empty()) {  // They are destroyed when they have heard of it.
        change();
    }
    EXPECT_TRUE(log_.contains("screen b.stop")) << log_;
    EXPECT_TRUE(log_.contains("menu.stop (new) c.start")) << log_;
    EXPECT_TRUE(log_.contains("~a"));
    EXPECT_TRUE(log_.contains("~b"));
    EXPECT_FALSE(log_.contains("a.start"));
}

/// There is one place for jobs that take long, and the first one is still in it.
TEST_F(LayersTest, DoesNotLoadWhatNobodyWantsAnyMore) {
    Gate started;
    Gate gate;
    bool has_loaded = false;
    open("a", {.load = [&](Loading&) {
             started.open();
             return gate.pass();
         }});
    change();
    std::ignore = started.pass();
    open("b", {.load = [&](Loading&) {
             has_loaded = true;
             return Result::OK;
         }});
    change();
    open("c");
    change();
    gate.open();
    waitForLoad();
    change();
    while (!layers_.cancelled_.empty()) {
        change();
    }
    EXPECT_TRUE(log_.contains("c.start")) << log_;
    EXPECT_FALSE(has_loaded);
}

TEST_F(LayersTest, WhoDoesNotWantToBeShownIsNoFailure) {
    show("menu");
    open("world", {.load = [](Loading&) { return Result::CANCELLED; }});
    change();
    waitForLoad();
    change();
    EXPECT_EQ(takeLog(), "~world");
}

TEST_F(LayersTest, AnotherOneCanBeOpenedFromEverywhere) {
    bool is_open = false;
    const auto open_next = [&] {
        if (!std::exchange(is_open, true)) {
            open("next");
        }
    };
    const auto open_and_say = [&](Result res) {
        return [&, res] {
            open_next();
            return res;
        };
    };
    const auto open_from_job = [&](Loading&) {
        Jobs::i().wait(Jobs::i().run({.lane = JobLane::MAIN}, open_next));
        return Result::OK;
    };
    struct Case {
        const char* where;
        Script old;
        Script now;
    };
    const std::vector<Case> cases{
        {.where = "simulate", .old = {.simulate = open_next}, .now = {}},
        {.where = "stop", .old = {.stop = open_next}, .now = {}},
        {.where = "destructor", .old = {.destroy = open_next}, .now = {}},
        {.where = "start", .old = {}, .now = {.start = open_and_say(Result::OK)}},
        {.where = "start that fails", .old = {}, .now = {.start = open_and_say(Result::NOK)}},
        {.where = "job of load", .old = {}, .now = {.load = open_from_job}},
    };
    for (const auto& [where, old, now] : cases) {
        is_open = false;
        open("old", old);
        change();
        waitForLoad();
        change();
        open("now", now);
        takeLog();
        for (int i = 0; i < 10 && !log_.contains("next.start"); ++i) {
            turn();
            Jobs::i().runLane(JobLane::MAIN);
            if (layers_.loading_) {
                waitForLoad();
            }
        }
        EXPECT_TRUE(log_.contains("next.start")) << where << ": " << log_;
    }
}

TEST_F(LayersTest, OverlaysLieOnTop) {
    show("world");
    layers_.push(make("hud"));
    layers_.push(make("map", {.pauses_game = true}));
    layers_.push(make("hint"));
    turn();
    EXPECT_EQ(takeLog(), "world.2 world.update world.draw hud.start map.start hint.start");
    EXPECT_TRUE(layers_.pauseGame());
    turn();
    EXPECT_EQ(takeLog(), "map.1 hint.1 map.update hint.update world.draw hud.draw map.draw hint.draw");
}

TEST_F(LayersTest, AnOverlayClosesItself) {
    show("world");
    const Layer* closing = nullptr;
    auto map = make("map", {.simulate = [&] { layers_.close(*closing); }, .pauses_game = true});
    closing = map.get();
    layers_.push(std::move(map));
    layers_.push(make("hint"));
    change();
    takeLog();
    turn();
    EXPECT_EQ(takeLog(), "map.1 hint.1 map.update hint.update world.draw map.draw hint.draw map.stop");
    EXPECT_FALSE(layers_.pauseGame());
    turn();
    EXPECT_EQ(takeLog(), "world.2 hint.2 world.update hint.update world.draw hint.draw ~map");

    // Before it was there, in its start(), and twice.
    for (const bool at_once : {true, false}) {
        auto toast = make("toast", {.start = [&] {
                              layers_.close(*closing);
                              return Result::OK;
                          }});
        closing = toast.get();
        layers_.push(std::move(toast));
        if (at_once) {
            layers_.close(*closing);
            layers_.close(*closing);
        }
        change();
        change();
        change();
        EXPECT_EQ(takeLog(), at_once ? "~toast" : "toast.start toast.stop ~toast");
    }
}

TEST_F(LayersTest, AnOverlayClosesTheNextOneBeforeItIsThere) {
    show("world");
    auto second = make("second");
    layers_.push(make("first", {.start = [&, closing = second.get()] {
                          layers_.close(*closing);
                          return Result::OK;
                      }}));
    layers_.push(std::move(second));
    layers_.push(make("third"));
    change();
    EXPECT_EQ(takeLog(), "first.start ~second third.start");
}

TEST_F(LayersTest, TheLowestOneCannotBeClosed) {
    auto world = make("world");
    const Layer& ref = *world;
    layers_.open(std::move(world), nullptr);
    change();
    waitForLoad();
    change();
    layers_.close(ref);
    takeLog();
    turn();
    turn();
    EXPECT_EQ(takeLog(), "world.1 world.update world.draw world.2 world.update world.draw");
}

TEST_F(LayersTest, AnOverlayThatFailsIsNotShown) {
    show("world");
    layers_.push(make("map", {.load = [](Loading&) { return Result::NOT_FOUND; }}));
    layers_.push(make("bag", {.start = [] { return Result::NOK; }}));
    change();
    EXPECT_EQ(takeLog(),
              "world: A layer cannot be shown on top of the others: NOT_FOUND "
              "bag.start world: A layer cannot be shown on top of the others: NOK");
}

/// What was pushed for the world must not lie on the menu that comes after it.
TEST_F(LayersTest, AnOverlayBelongsToTheScreenThatHasPushedIt) {
    show("world", {.stop = [&] { layers_.push(make("score")); }});
    open("menu");
    change();
    waitForLoad();
    layers_.push(make("pause"));
    change();
    EXPECT_EQ(takeLog(), "pause.start pause.stop world.stop (new) menu.start ~score");
    turn();
    EXPECT_EQ(takeLog(), "menu.1 menu.update menu.draw ~pause ~world");
}

TEST_F(LayersTest, LivesUntilTheRenderThreadIsDoneWithItsLastPacket) {
    show("menu");
    behind_ = 3;
    turn();
    open("world");
    change();
    waitForLoad();
    change();
    const u64 last = packet_;
    takeLog();
    while (!takeLog().contains("~menu")) {
        turn();
        ASSERT_LE(packet_, last + 10);
    }
    EXPECT_EQ(packet_ - behind_, last + 1) << "The render thread has the packet after the last one with the menu";
}

TEST_F(LayersTest, TheEndWaitsForWhatLoads) {
    show("menu");
    Gate started;
    bool has_ended = false;
    layers_.open(make("world", {.load =
                                    [&](Loading& loading) {
                                        started.open();
                                        std::ignore = waitForCancel(loading);
                                        // The end waits for this thread, and this thread for a job of the main thread.
                                        Jobs::i().wait(Jobs::i().run({.lane = JobLane::MAIN}, [&] { has_ended = true; }));
                                        return Result::OK;
                                    }}),
                 make("screen", {.stop = [&] { open("too late"); }}));
    layers_.push(make("pause"));
    change();
    std::ignore = started.pass();
    takeLog();
    layers_.end();
    EXPECT_TRUE(has_ended);
    EXPECT_EQ(takeLog(), "screen.stop ~too late pause.stop menu.stop");
    open("never");
    layers_.push(make("never"));
    EXPECT_EQ(takeLog(), "~never ~never");
    layers_.clear();
    EXPECT_FALSE(layers_.loading() != nullptr);
    EXPECT_TRUE(log_.contains("~world") && log_.contains("~menu") && log_.contains("~screen") && log_.contains("~pause")) << log_;
}

TEST_F(LayersTest, EverybodyWhoIsSeenMayRefuseToClose) {
    show("world", {.may_close = false});
    layers_.push(make("hint"));
    change();
    takeLog();
    EXPECT_FALSE(layers_.mayClose());
    EXPECT_EQ(takeLog(), "hint.close? world.close?");

    layers_.open(make("menu", {.load = [](Loading& loading) { return waitForCancel(loading); }}), make("screen"));
    change();
    takeLog();
    EXPECT_TRUE(layers_.mayClose()) << "Nobody can answer under a loading screen";
    EXPECT_EQ(takeLog(), "screen.close?");
}
