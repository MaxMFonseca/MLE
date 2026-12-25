#include <array>
#include <map>
#include <random>
#include <string>
#include <string_view>

#include "SourceOf.h"
#include "TestUtils.h"
#include "mle/core/Allocations.h"
#include "mle/core/Threads.h"
#include "mle/input/Input.h"

using input::Event;
using input::EventType;
using input::KeyModFlagBits;
using input::Source;

namespace {
const Source W = sourceOf("w");
const Source S = sourceOf("s");

class InputTest : public ::testing::Test {
  protected:
    static void SetUpTestSuite() { threads::setCurrent(ThreadRole::MAIN, "main"); }

    static void press(Source source) { Input::i().push({.type = EventType::PRESS, .source = source}); }
    static void release(Source source) { Input::i().push({.type = EventType::RELEASE, .source = source}); }
    static void axis(Source source, vec2f value) { Input::i().push({.type = EventType::AXIS, .source = source, .value = value}); }

    /// Starts an update and writes down what is in it: "+w -w"
    static std::string update() {
        Input::i().begin();
        std::string ret;
        for (const Event& event : Input::i().events()) {
            constexpr std::string_view SIGNS = "+*-=";
            const auto type = as<usize>(event.type);
            ret += ret.empty() ? "" : " ";
            ret += type < SIGNS.size() ? fmt::format("{}{}", SIGNS[type], event.source) : enumName(event.type);
        }
        return ret;
    }

    static void consumeAll() {
        for (Event& event : Input::i().events()) {
            event.consumed = true;
        }
    }

  private:
    ServiceScope<Input> input_;
};
}  // namespace

TEST_F(InputTest, EventsBelongToTheNextUpdateOnly) {
    press(W);
    release(W);
    press(S);
    EXPECT_TRUE(Input::i().events().empty());
    EXPECT_FALSE(Input::i().held(W));

    EXPECT_EQ(update(), "+w -w +s");
    EXPECT_FALSE(Input::i().held(W));
    EXPECT_TRUE(Input::i().held(S));

    EXPECT_EQ(update(), "");
    EXPECT_TRUE(Input::i().held(S));
}

TEST_F(InputTest, AConsumedPressIsNotHeldUntilTheNextOne) {
    press(W);
    update();
    EXPECT_TRUE(Input::i().held(W));  // Nobody has consumed it yet.
    consumeAll();
    EXPECT_FALSE(Input::i().held(W));
    update();
    EXPECT_FALSE(Input::i().held(W));

    // Who took the press hears of its end.
    release(W);
    press(W);
    EXPECT_EQ(update(), "-w +w");
    EXPECT_TRUE(Input::i().held(W));
}

TEST_F(InputTest, ConsumingOnePressLeavesTheOthersAlone) {
    press(W);
    update();
    press(S);
    press(Source::MOUSE_LEFT);
    update();
    Input::i().events()[0].consumed = true;
    EXPECT_TRUE(Input::i().held(W));
    EXPECT_FALSE(Input::i().held(S));
    EXPECT_TRUE(Input::i().held(Source::MOUSE_LEFT));
    release(S);
    update();
    EXPECT_TRUE(Input::i().held(W));
    EXPECT_TRUE(Input::i().held(Source::MOUSE_LEFT));
}

TEST_F(InputTest, LosingTheFocusReleasesEverythingOnce) {
    Input::i().push({.type = EventType::PRESS, .mods = KeyModFlagBits::SHIFT, .source = W});
    press(Source::MOUSE_LEFT);
    axis(Source::PAD_LSTICK, {0.5F, 1.0F});
    update();
    consumeAll();

    Input::i().push({.type = EventType::RELEASE});
    release(W);  // SDL can still report it.
    EXPECT_EQ(update(), "-none -w -mouse_left =pad:lstick") << "the first one says that the player has not let go";
    EXPECT_FALSE(Input::i().held(Source::MOUSE_LEFT));
    EXPECT_EQ(Input::i().value(Source::PAD_LSTICK), vec2f{});

    press(Source::MOUSE_LEFT);
    EXPECT_EQ(update(), "+mouse_left");
    EXPECT_TRUE(Input::i().events()[0].mods.none());
}

TEST_F(InputTest, KeysThatSDLDoesNotKnowNeverMix) {
    const Source a = sourceOf("system_key:200");
    const Source b = sourceOf("system_key:201");
    press(a);
    press(b);
    press(a);  // This is how SDL repeats them.
    EXPECT_EQ(update(), "+system_key:200 +system_key:201 *system_key:200");
    release(a);
    EXPECT_EQ(update(), "-system_key:200");
    EXPECT_FALSE(Input::i().held(a));
    EXPECT_TRUE(Input::i().held(b));
    release(b);
    EXPECT_EQ(update(), "-system_key:201");
    EXPECT_FALSE(Input::i().held(b));
}

TEST_F(InputTest, OnlyWhatWasPressedIsRepeatedAndReleased) {
    Input::i().push({.type = EventType::REPEAT, .source = W});
    release(W);
    release(Source::MOUSE_LEFT);
    press(Source::MOUSE_LEFT);
    press(Source::MOUSE_LEFT);
    Input::i().push({.type = EventType::RELEASE});
    Input::i().push({.type = EventType::RELEASE});
    EXPECT_EQ(update(), "+mouse_left -none -mouse_left -none");
}

TEST_F(InputTest, SticksStayWhereTheyAre) {
    axis(Source::PAD_LSTICK, {0.0F, 0.25F});
    axis(Source::PAD_LSTICK, {0.0F, 0.75F});
    axis(Source::PAD_LT, {1.0F, 0.0F});
    update();
    EXPECT_EQ(Input::i().value(Source::PAD_LSTICK), (vec2f{0.0F, 0.75F}));
    update();
    EXPECT_EQ(Input::i().value(Source::PAD_LSTICK), (vec2f{0.0F, 0.75F}));
    EXPECT_EQ(Input::i().value(Source::PAD_LT), (vec2f{1.0F, 0.0F}));
    EXPECT_EQ(Input::i().value(Source::PAD_RSTICK), vec2f{});

    axis(Source::PAD_LSTICK, {});
    update();
    EXPECT_EQ(Input::i().value(Source::PAD_LSTICK), vec2f{});
    EXPECT_EQ(Input::i().value(Source::PAD_LT), (vec2f{1.0F, 0.0F}));
}

TEST_F(InputTest, AConsumedStickCountsAgainWhenItMoves) {
    axis(Source::PAD_LSTICK, {1.0F, 0.0F});
    update();
    consumeAll();
    EXPECT_EQ(Input::i().value(Source::PAD_LSTICK), vec2f{});
    update();
    EXPECT_EQ(Input::i().value(Source::PAD_LSTICK), vec2f{});
    axis(Source::PAD_LSTICK, {0.9F, 0.0F});
    update();
    EXPECT_EQ(Input::i().value(Source::PAD_LSTICK), (vec2f{0.9F, 0.0F}));
}

TEST_F(InputTest, TheWheelCountsForOneUpdate) {
    axis(Source::WHEEL, {3.0F, 0.0F});
    axis(Source::WHEEL_X, {-1.0F, 0.0F});
    axis(Source::WHEEL, {-1.0F, 0.0F});
    EXPECT_EQ(update(), "=wheel =wheel_x =wheel");
    EXPECT_EQ(Input::i().value(Source::WHEEL).x, 2.0F);
    EXPECT_EQ(Input::i().value(Source::WHEEL_X).x, -1.0F);
    Input::i().events()[0].consumed = true;
    EXPECT_EQ(Input::i().value(Source::WHEEL).x, -1.0F);
    update();
    EXPECT_EQ(Input::i().value(Source::WHEEL).x, 0.0F);
}

TEST_F(InputTest, NeighboursOfTheSameKindAreOneEvent) {
    axis(Source::WHEEL, {1.0F, 0.0F});
    axis(Source::WHEEL, {2.0F, 0.0F});
    axis(Source::PAD_LSTICK, {0.6F, 0.0F});
    axis(Source::PAD_LSTICK, {1.0F, 0.0F});
    axis(Source::PAD_RT, {0.1F, 0.0F});
    axis(Source::PAD_RT, {0.2F, 0.0F});
    EXPECT_EQ(update(), "=wheel =pad:lstick =pad:rt");
    EXPECT_EQ(Input::i().value(Source::WHEEL).x, 3.0F) << "the wheel has moved so much";
    EXPECT_EQ(Input::i().value(Source::PAD_LSTICK).x, 1.0F) << "the stick is there now";
    EXPECT_EQ(Input::i().value(Source::PAD_RT).x, 0.2F);
}

TEST_F(InputTest, JoiningEventsLosesNoPress) {
    axis(Source::PAD_RT, {1.0F, 0.0F});
    axis(Source::PAD_RT, {0.0F, 0.0F});
    axis(Source::PAD_LSTICK, {0.0F, 1.0F});
    axis(Source::PAD_LSTICK, {0.0F, -1.0F});
    axis(Source::WHEEL, {1.0F, 0.0F});
    axis(Source::WHEEL, {-1.0F, 0.0F});
    EXPECT_EQ(update(), "=pad:rt =pad:rt =pad:lstick =pad:lstick =wheel =wheel");
}

TEST_F(InputTest, JoiningEventsLosesNoRelease) {
    axis(Source::PAD_RT, {1.0F, 0.0F});
    update();
    for (const f32 value : {0.35F, 0.45F}) {  // It is up below 0.4, and stays up until 0.5.
        axis(Source::PAD_RT, {value, 0.0F});
    }
    update();
    EXPECT_FALSE(Input::i().held(Source::PAD_RT));
}

TEST_F(InputTest, TheCursorKnowsWhereItIsAndHowFarItMoved) {
    const auto move = [](vec2f to, vec2f by) { Input::i().push({.type = EventType::CURSOR, .source = Source::MOUSE, .cursor = to, .value = by}); };
    move({10.0F, 10.0F}, {1.0F, 2.0F});
    press(Source::MOUSE_LEFT);
    move({14.0F, 9.0F}, {4.0F, -1.0F});
    release(Source::MOUSE_LEFT);
    update();
    EXPECT_EQ(Input::i().events()[1].cursor, (vec2f{10.0F, 10.0F}));
    EXPECT_EQ(Input::i().events()[3].cursor, (vec2f{14.0F, 9.0F}));
    EXPECT_EQ(Input::i().cursor().pos, (vec2f{14.0F, 9.0F}));
    EXPECT_EQ(Input::i().cursor().movement, (vec2f{5.0F, 1.0F}));
    EXPECT_TRUE(Input::i().cursor().inside);
    EXPECT_EQ(Input::i().value(Source::MOUSE), (vec2f{5.0F, -1.0F}));  // Up is positive like on a stick.

    Input::i().push({.type = EventType::CURSOR, .inside = false, .source = Source::MOUSE});
    update();
    EXPECT_FALSE(Input::i().cursor().inside);
    EXPECT_EQ(Input::i().cursor().pos, (vec2f{14.0F, 9.0F}));
    EXPECT_EQ(Input::i().cursor().movement, vec2f{});
}

TEST_F(InputTest, TheUIIsAskedInEveryUpdate) {
    update();
    Input::i().setOverUi(true);
    EXPECT_TRUE(Input::i().cursor().over_ui);
    update();
    EXPECT_FALSE(Input::i().cursor().over_ui);
}

TEST_F(InputTest, EveryEventKnowsTheModifiers) {
    Input::i().push({.type = EventType::PRESS, .mods = KeyModFlagBits::CTRL, .source = sourceOf("left_ctrl")});
    press(Source::MOUSE_LEFT);
    axis(Source::WHEEL, {1.0F, 0.0F});
    Input::i().push({.type = EventType::RELEASE, .source = sourceOf("left_ctrl")});
    release(Source::MOUSE_LEFT);
    update();
    const auto events = Input::i().events();
    EXPECT_EQ(events[1].mods, KeyModFlagBits::CTRL);
    EXPECT_EQ(events[2].mods, KeyModFlagBits::CTRL);
    EXPECT_TRUE(events[4].mods.none());
}

TEST_F(InputTest, LabelsFollowTheGamepad) {
    EXPECT_EQ(Input::i().label(Source::PAD_A), "A");
    const u32 version = Input::i().labelsVersion();
    Input::i().changeLabels(SDL_GAMEPAD_TYPE_PS5);
    EXPECT_NE(Input::i().labelsVersion(), version);
    EXPECT_EQ(Input::i().label(Source::PAD_A), "Cross");
}

TEST_F(InputTest, AnUpdateTakesNoMemory) {
    if constexpr (!COUNTS_ALLOCATIONS) {
        GTEST_SKIP() << "only debug builds count";
    }
    u32 before = 0;
    for (int i = 0; i < 20; ++i) {
        if (i == 10) {
            before = threadAllocations();  // By now it has all that it needs.
        }
        press(W);
        axis(Source::PAD_LSTICK, {as<f32>(i % 2), 0.0F});
        Input::i().push({.type = EventType::TEXT, .text = "w"});
        release(W);
        Input::i().begin();
        Input::i().update(0.01F);
    }
    EXPECT_EQ(threadAllocations(), before);
}

// A second Input, as simple as possible, sees the same events.
TEST_F(InputTest, RandomEventsNeverLeaveAnythingHeld) {
    constexpr std::array SOURCES = {Source::ENTER, Source::ESCAPE, Source::MOUSE_LEFT, Source::PAD_A, Source::SYSTEM_KEY};
    std::mt19937 rng{7};  // NOLINT(bugprone-random-generator-seed) A mistake has to come again.
    const auto random = [&rng](usize n) { return rng() % n; };

    std::map<Source, bool> down;      // For those that are down: nobody has consumed the press.
    std::map<Source, bool> physical;  // What the fingers do, whoever has the focus.
    for (int i = 0; i < 20'000; ++i) {
        for (usize n = random(4); n > 0; --n) {
            const Source source = SOURCES.at(random(SOURCES.size()));
            if (random(20) == 0) {
                Input::i().push({.type = EventType::RELEASE});
            } else if (random(10) == 0) {
                press(source);  // Without the release before it.
                physical[source] = true;
            } else {
                physical[source] ? release(source) : press(source);
                physical[source] = !physical[source];
            }
        }

        Input::i().begin();
        for (Event& event : Input::i().events()) {
            event.consumed = random(4) == 0;
            if (event.source == Source::NONE) {
                continue;  // The focus is lost.
            }
            if (event.type == EventType::PRESS) {
                ASSERT_TRUE(down.emplace(event.source, !event.consumed).second) << "a second press without a release";
            } else if (event.type == EventType::RELEASE) {
                ASSERT_EQ(down.erase(event.source), 1U) << "a release without a press";
            } else {
                ASSERT_EQ(event.type, EventType::REPEAT);
                ASSERT_TRUE(down.contains(event.source));
            }
        }
        for (const Source source : SOURCES) {
            const auto it = down.find(source);
            ASSERT_EQ(Input::i().held(source), it != down.end() && it->second) << input::name(source) << " in update " << i;
        }
    }
}
