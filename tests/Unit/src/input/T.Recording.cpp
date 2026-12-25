#include <bit>
#include <filesystem>
#include <fstream>
#include <limits>
#include <random>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "ActionsTest.h"
#include "mle/core/SaveFile.h"
#include "mle/input/Recording.h"
#include "mle/utils/File.h"

using input::Recording;

namespace {
class RecordingTest : public ActionsTest {
  protected:
    void SetUp() override {
        ActionsTest::SetUp();
        load(R"(return {
            game = {
                move = { axis2 = "w a s d, pad:lstick" },
                look = { axis2 = "mouse" },
                zoom = { axis = "wheel" },
                dash = { "space, pad:a, pad:lstick_up", repeats = true },
                next = "wheel_up",
                save = "ctrl+s",
            },
            menu = { up = "w", confirm = "space" },
        })");
        game_ = Input::i().pushContext("game");
    }

    f32 randomValue() { return std::uniform_real_distribution{-1.0F, 1.0F}(rng_); }

    void pushRandomEvent() {
        const auto source = std::vector<std::string_view>{"w", "a", "s", "space", "left_ctrl", "pad:a"}[rng_() % 6];
        switch (rng_() % 9) {
            case 0:
                axis("pad:lstick", {randomValue(), randomValue()});
                break;
            case 1:
                axis("wheel", {randomValue(), 0.0F});
                break;
            case 2:
                Input::i().push(
                    {.type = EventType::CURSOR, .inside = rng_() % 5 != 0, .cursor = {randomValue(), 5.0F}, .value = {randomValue(), randomValue()}});
                break;
            case 3:
                Input::i().push({.type = EventType::TEXT, .text = "ö"});
                break;
            case 4:
                loseFocus();
                break;
            case 5:
            case 6:
                release(source);
                break;
            default:
                press(source, rng_() % 3 == 0 ? KeyModFlagBits::CTRL : KeyModFlags{});
        }
    }

    /// What a game does with one update, and everything it has seen, to the bit. The time is only a wish, a replay has its own.
    std::string play(int i, f32 dt) {
        if (i % 50 == 20) {
            menu_ = Input::i().pushContext("menu", Context::EXCLUSIVE);
        } else if (i % 50 == 30) {
            menu_.reset();
        }
        Input::i().begin();
        std::string ret;
        for (auto& event : Input::i().events()) {
            event.consumed = event.source == Source::PAD_A && i % 3 == 0;
            ret += fmt::format("{} {} {} {} {}, ", event.type, event.source, bits(event.value), bits(event.cursor), event.text);
        }
        Input::i().update(dt);
        for (const auto* const name : {"game.move", "game.look", "game.zoom", "game.dash", "game.next", "game.save", "menu.up", "menu.confirm"}) {
            const auto& a = Input::i().action(name);
            ret += fmt::format("{} {} {} {} {}, ", of(name), a.presses, std::bit_cast<u32>(a.held_s), std::bit_cast<u32>(a.value), bits(a.axis));
        }
        const auto& cursor = Input::i().cursor();
        return ret + fmt::format("{} {} {}", bits(cursor.pos), bits(cursor.movement), cursor.inside);
    }
    static vec2u bits(vec2f v) { return {std::bit_cast<u32>(v.x), std::bit_cast<u32>(v.y)}; }

    /// Has something of everything. The files that are not good are made from it, byte by byte.
    static void recordAll() {
        ASSERT_EQ(Input::i().record("good"), Result::OK);
        update();
        press("s", KeyModFlagBits::CTRL);
        axis("pad:lstick", {0.5F, -1.0F});
        update();
        Input::i().push({.type = EventType::TEXT, .text = "ö"});
        update();
        ASSERT_EQ(Input::i().record(), Result::OK);
        ASSERT_TRUE(Recording::load(fileOf("good")).has_value());
    }

    [[nodiscard]] static Path fileOf(const std::string& name) { return Paths::i().user() / "recordings" / (name + ".input"); }

    std::mt19937 rng_{3};  // NOLINT(bugprone-random-generator-seed) A mistake has to come again.
    ContextHnd game_;
    ContextHnd menu_;
};
}  // namespace

TEST_F(RecordingTest, AReplayIsTheSameToTheBit) {
    std::vector<std::string> recorded;
    press("w");  // What was held before is no part of the recording.
    axis("pad:lstick", {0.0F, 1.0F});
    axis("wheel", {0.7F, 0.0F});
    update();
    ASSERT_EQ(Console::i().run("input.record random"), Result::OK);
    play(0, DT);
    axis("pad:lstick", {0.0F, 0.9F});
    for (int i = 1; i <= 1000; ++i) {
        for (u32 n = rng_() % 4; n > 0; --n) {
            pushRandomEvent();
        }
        recorded.push_back(play(i, std::uniform_real_distribution{0.001F, 0.3F}(rng_)));
    }
    ASSERT_EQ(Console::i().run("input.record"), Result::OK);

    for (int again = 0; again < 2; ++again) {
        press("w");
        press("space");
        update();
        ASSERT_EQ(Console::i().run("input.replay random"), Result::OK);
        play(0, DT);
        for (int i = 1; i <= 1000; ++i) {
            ASSERT_TRUE(Input::i().replaying());
            press("d");  // What the player does now does not matter.
            loseFocus();
            ASSERT_EQ(play(i, 5.0F), recorded[as<usize>(i - 1)]) << i;
        }
        // Then it is over, and nothing is held.
        update();
        EXPECT_FALSE(Input::i().replaying());
        EXPECT_FALSE(Input::i().action("game.dash").down);
        EXPECT_EQ(axis("game.move"), vec2f{});
        press("w");
        update();
        EXPECT_EQ(axis("game.move"), (vec2f{0.0F, 1.0F}));
    }
}

TEST_F(RecordingTest, EveryUpdateOfATurnIsInIt) {
    std::vector<std::string> seen;
    const auto turn = [&seen](int updates) {
        Input::i().begin();
        for (; updates > 0; --updates) {
            Input::i().update(DT);
            seen.push_back(fmt::format("{} {} {}", of("game.dash"), axis("game.move"), Input::i().usesGamepad()));
        }
    };
    ASSERT_EQ(Input::i().record("steps"), Result::OK);
    for (const int updates : {2, 3, 0, 1, 0, 0, 0, 4, 1, 1, 0, 2}) {  // After a hitch several, and on a fast screen none
        Input::i().held(sourceOf("w")) ? release("w") : press("w");
        tap("pad:a");
        turn(updates);
    }
    ASSERT_EQ(Input::i().record(), Result::OK);
    const auto recorded = std::exchange(seen, {});

    ASSERT_EQ(Input::i().replay("steps"), Result::OK);
    while (seen.size() < recorded.size()) {
        turn(0);
        turn(1);
        EXPECT_TRUE(Input::i().replaying());
    }
    EXPECT_EQ(seen, recorded);
    turn(0);
    EXPECT_FALSE(Input::i().replaying());
}

TEST_F(RecordingTest, EscapeEndsAReplay) {
    ASSERT_EQ(Input::i().record("walk"), Result::OK);
    update();
    press("w");
    for (int i = 0; i < 100; ++i) {
        update();
    }
    ASSERT_EQ(Input::i().record(), Result::OK);
    release("w");
    update();

    ASSERT_EQ(Input::i().replay("walk"), Result::OK);
    update();
    update();
    EXPECT_EQ(axis("game.move"), (vec2f{0.0F, 1.0F}));
    press("escape");
    update();
    EXPECT_FALSE(Input::i().replaying());
    EXPECT_EQ(axis("game.move"), vec2f{});
}

TEST_F(RecordingTest, TheEndOfTheEngineIsTheEndOfARecording) {
    ASSERT_EQ(Input::i().record("walk"), Result::OK);
    update();
    tap("w");
    update(0.5F);
    menu_.reset();
    game_.reset();
    input_.reset();
    const auto recording_r = Recording::load(fileOf("walk"));
    ASSERT_TRUE(recording_r.has_value());
    ASSERT_EQ(recording_r->updates.size(), 2U);
    EXPECT_EQ(recording_r->updates[1].dt, 0.5F);
    EXPECT_EQ(recording_r->updates[1].events.size(), 2U);
}

TEST_F(RecordingTest, ANameIsNoPath) {
    for (const auto* const name : {"../settings", "a/b", "a.b", "C:x", " "}) {
        EXPECT_EQ(Input::i().record(name), Result::INVALID_ARGUMENT) << name;
        EXPECT_EQ(Input::i().replay(name), Result::INVALID_ARGUMENT) << name;
    }
    EXPECT_EQ(Input::i().replay("nothing"), Result::NOT_FOUND);
    EXPECT_FALSE(Input::i().replaying());
}

TEST_F(RecordingTest, ADamagedFileIsAnError) {
    recordAll();
    recordAll();  // Now the first one is the backup of the second one, and nobody has asked for that.
    const auto good = readFileBytes(fileOf("good")).value();
    const auto load = [](const Bytes& bytes) {
        std::filesystem::remove(fileOf("bad"));
        std::ofstream{fileOf("bad"), std::ios::binary}.write(rAs<const char*>(bytes.data()), as<std::streamsize>(bytes.size()));
        return Recording::load(fileOf("bad"));
    };
    for (usize i = 0; i < good.size(); ++i) {
        auto bad = good;
        bad[i] ^= 1U << (i % 8);
        ASSERT_FALSE(load(bad).has_value()) << i;
        ASSERT_FALSE(load({good.begin(), good.begin() + as<std::ptrdiff_t>(i)}).has_value()) << i;
    }
    EXPECT_NE(Input::i().replay("bad"), Result::OK);
    EXPECT_FALSE(Input::i().replaying());
    std::filesystem::resize_file(fileOf("good"), good.size() - 1);
    EXPECT_EQ(Input::i().replay("good"), Result::CORRUPTED);
}

TEST_F(RecordingTest, NonsenseWithTheRightChecksumIsAnErrorToo) {
    recordAll();
    const auto good = SaveFile::read(fileOf("good")).value();
    const auto load = [&](const Bytes& bytes, u32 version = 1) {
        EXPECT_EQ(SaveFile::write(fileOf("bad"), version, bytes), Result::OK);
        return Recording::load(fileOf("bad"));
    };
    EXPECT_TRUE(load(good.bytes).has_value());
    EXPECT_EQ(load({}).error(), Result::CORRUPTED);
    auto longer = good.bytes;
    longer.push_back(0);
    EXPECT_EQ(load(longer).error(), Result::CORRUPTED);
    for (usize i = 0; i < good.bytes.size(); i += 3) {
        ASSERT_EQ(load({good.bytes.begin(), good.bytes.begin() + as<std::ptrdiff_t>(i)}).error(), Result::CORRUPTED) << i;
        // A larger number somewhere: a longer list, a type that does not exist, or only another value. It never ends in a crash.
        auto bad = good.bytes;
        bad[i] = 0xFF;
        std::ignore = load(bad);
    }
    EXPECT_EQ(load(good.bytes, 2).error(), Result::VERSION_MISMATCH);
}

TEST_F(RecordingTest, EventsThatNoWindowSendsAreHarmless) {
    Recording strange{.updates = {{.dt = DT}, {.dt = DT}, {.dt = 3000.0F}}};
    for (const auto type : {EventType::REPEAT, EventType::RELEASE, EventType::PRESS, EventType::AXIS, EventType::CURSOR}) {
        for (const auto* const source : {"none", "w", "mouse", "wheel", "wheel_up", "pad:lstick", "pad:lstick_up", "pad:rt", "system_key:65535"}) {
            for (auto& update : strange.updates) {
                update.events.push_back({.type = type, .source = sourceOf(source), .value = {3e38F, -3e38F}});
            }
        }
    }
    ASSERT_EQ(strange.save(fileOf("strange")), Result::OK);
    ASSERT_EQ(Input::i().replay("strange"), Result::OK);
    for (int i = 0; i < 6; ++i) {
        update();
    }
    EXPECT_FALSE(Input::i().replaying());
    EXPECT_FALSE(Input::i().action("game.dash").down);
    tap("space");
    update();
    EXPECT_EQ(of("game.dash"), "+-");

    constexpr f32 NO_NUMBER = std::numeric_limits<f32>::quiet_NaN();
    for (Recording bad : {
             Recording{.updates = {{.dt = -1.0F}}},
             Recording{.updates = {{.dt = 1e10F}}},
             Recording{.updates = {{.dt = NO_NUMBER}}},
             Recording{.updates = {{.dt = DT, .events = {{.type = EventType::AXIS, .source = Source::PAD_RT, .value = {NO_NUMBER, 0.0F}}}}}},
         }) {
        ASSERT_EQ(bad.save(fileOf("strange")), Result::OK);
        EXPECT_EQ(Input::i().replay("strange"), Result::CORRUPTED) << bad.updates[0].dt;
    }
}
