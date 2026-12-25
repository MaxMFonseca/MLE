#include <algorithm>
#include <chrono>
#include <limits>
#include <map>
#include <numbers>
#include <set>

#include "GameAudio.h"
#include "mle/utils/RNG.h"

using namespace mle::audio;

namespace {
class AudioEvents : public GameAudio {
  protected:
    using Gains = std::vector<f32>;

    void SetUp() override {
        GameAudio::SetUp();
        writeSound("steady.wav", longSteady());
        writeSound("loop.wav", makeSound({.frames = 9'000, .loop_start = 1'000}, numbered));
        writeTable("buses", R"(
            combat = { parent = "sfx", voices = 3 }, sfx = { voices = 4 }, menu = { parent = "ui" },
            snapshots = { paused = { sfx = { pause = true } } },
        )");
    }

    void beginWith(std::string_view events) {
        writeTable("events", events);
        begin();
    }

    /// How loud something is that nothing else disturbs, left and right.
    static vec2f listenTo(EventName event, const PlayCI& ci) {
        vec2f ret{0.0F};
        {
            const auto voice = Audio::i().start(event, ci);
            ret = level() / 0.5F;
        }
        EXPECT_EQ(level(), vec2f(0.0F));
        return ret;
    }
    static Gains play(EventName event, const PlayCI& ci) {
        Audio::i().play(event, ci);
        Audio::i().update(DT);
        return gains(event.text());
    }
    /// The frame of loop.wav that is heard at the end.
    static f32 frameOf(const Output& out) { return out.left.back() * 32'768.0F / 2.0F; }
    /// The one that should be heard so many updates after its start.
    static f32 frameAfter(u64 updates) {
        constexpr u64 LENGTH = 9'000;
        constexpr u64 LOOP_START = 1'000;
        const u64 frame = (updates * UPDATE) - LATENCY - 1;
        return as<f32>(frame < LENGTH ? frame : LOOP_START + ((frame - LENGTH) % (LENGTH - LOOP_START)));
    }
};
}  // namespace

TEST_F(AudioEvents, AreAsLoudAsTheirDistanceOnTheGroundSays) {
    beginWith(R"(hit = { variants = { "steady.wav" }, spatial = { near = 10, far = 30 } }, flat = { variants = { "steady.wav" }, volume = 0.5 })");
    Audio::i().setListener({.focus = {100.0F, 50.0F}});
    struct Case {
        f32 distance;
        f32 gain;
    };
    for (const auto& [distance, gain] : {Case{0.0F, 1.0F}, {10.0F, 1.0F}, {20.0F, 0.25F}, {25.0F, 0.0625F}, {30.0F, 0.0F}, {1'000.0F, 0.0F}}) {
        const auto heard = listenTo("hit", {.pos = vec2f{100.0F, 50.0F + distance}});
        EXPECT_NEAR(heard.x, gain, 0.0001F) << distance;
        EXPECT_NEAR(heard.y, gain, 0.0001F) << distance;
    }
    EXPECT_NEAR(listenTo("hit", {.intensity = 0.5F}).x, 0.5F, 0.0001F) << "without a place it is at the listener";
    EXPECT_NEAR(listenTo("flat", {.pos = vec2f{1'000.0F}}).x, 0.5F, 0.0001F) << "an event without `spatial` is the same everywhere";
}

TEST_F(AudioEvents, AreOnTheirSideOfTheScreen) {
    beginWith(R"(hit = { variants = { "steady.wav" }, spatial = { near = 10, far = 100, pan = 0.6 } })");
    const auto look = [](f32 yaw, vec2f pos) {
        Audio::i().setListener({.yaw = yaw});
        return listenTo("hit", {.pos = pos});
    };
    constexpr f32 HALF_TURN = std::numbers::pi_v<f32>;
    const auto left = look(0.0F, {-10.0F, 0.0F});
    EXPECT_GT(left.x, 1.5F * left.y);
    EXPECT_NEAR(glm::length(left), glm::length(vec2f{1.0F}), 0.001F) << "both sides together are always equally loud";
    const auto turned = look(HALF_TURN, {-10.0F, 0.0F});
    EXPECT_NEAR(turned.x, left.y, 0.0001F);
    EXPECT_NEAR(turned.y, left.x, 0.0001F);
    EXPECT_NEAR(look(HALF_TURN / 2.0F, {0.0F, 10.0F}).x, left.x, 0.0001F) << "the camera looks to where x grows, so y grows to the left";
    const auto higher = look(0.0F, {-10.0F, 50.0F});
    EXPECT_NEAR(higher.x / higher.y, left.x / left.y, 0.001F) << "up and down on the screen makes no difference";
    const auto further = look(0.0F, {-60.0F, 0.0F});
    EXPECT_GT(further.x / further.y, left.x / left.y);
    EXPECT_GT(further.y, 0.0F) << "never on one side only";
}

TEST_F(AudioEvents, MoveWithoutAJump) {
    beginWith(R"(hit = { variants = { "steady.wav" }, spatial = { near = 5, far = 40 } })");
    const auto voice = Audio::i().start("hit", {.pos = vec2f{10.0F, 0.0F}});
    f32 last = level().x;
    f32 lowest = last;
    for (int i = 0; i < 60; ++i) {
        Audio::i().setListener({.focus = {as<f32>(i) * 0.3F, 0.0F}, .yaw = as<f32>(i) * 0.1F});
        voice.setGain(i % 20 < 10 ? 1.0F : 0.2F);
        const auto out = run(1);
        EXPECT_LT(std::max(std::abs(out.left.front() - last), biggestStep(out.left)), 0.001F);
        last = out.left.back();
        lowest = std::min(lowest, last);
    }
    EXPECT_LT(lowest, 0.1F);
}

TEST_F(AudioEvents, HundredsOfHitsBecomeAFewSoundsThatAreALittleLouder) {
    beginWith(R"(hit = {
        variants = { "steady.wav" }, bus = "ui", limit = { instances = 4 },
        coalesce = { window_ms = 80, gain_per_doubling = 0.08, max_gain = 1.2 },
    })");
    Audio::i().play("hit");
    EXPECT_EQ(play("hit", {}), Gains{1.08F}) << "one doubling";
    run(6);  // Its window is over.
    for (int i = 0; i < 499; ++i) {
        Audio::i().play("hit", {.intensity = i == 250 ? 0.5F : 0.3F, .key = 1});
    }
    EXPECT_EQ(play("hit", {.intensity = 0.3F, .key = 1}), (Gains{1.08F, 0.6F})) << "as loud as the loudest of them, and never above max_gain";
    EXPECT_EQ(count("hit", PlayResult::PLAYED), 2U);
    EXPECT_EQ(count("hit", PlayResult::JOINED), 500U);
    for (u64 i = 0; i < 500; ++i) {
        Audio::i().play("hit", {.key = i % 10});
    }
    Audio::i().update(DT);
    EXPECT_EQ(gains("hit").size(), 4U) << "ten keys, but the event has a limit";
}

TEST_F(AudioEvents, AHitThatIsMuchLouderIsHeardFromItsBeginning) {
    beginWith(R"(hit = { variants = { "steady.wav" }, coalesce = { window_ms = 80 } })");
    EXPECT_EQ(play("hit", {.intensity = 0.1F}).size(), 1U);
    const auto joined = play("hit", {.intensity = 0.15F});
    ASSERT_EQ(joined.size(), 1U);
    EXPECT_GT(joined[0], 0.15F);
    EXPECT_EQ(play("hit", {.intensity = 1.0F}).size(), 2U);
}

TEST_F(AudioEvents, DuringTheCooldownAHitThatIsMuchLouderJoinsLikeTheOthers) {
    beginWith(R"(hit = { variants = { "steady.wav" }, limit = { cooldown_ms = 40 }, coalesce = { window_ms = 80 } })");
    play("hit", {.intensity = 0.1F});
    const auto joined = play("hit", {.intensity = 1.0F});
    ASSERT_EQ(joined.size(), 1U);
    EXPECT_GE(joined[0], 1.0F);
}

TEST_F(AudioEvents, ACooldownIsForEachKey) {
    beginWith(R"(hit = { variants = { "steady.wav" }, limit = { cooldown_ms = 40 } })");
    for (int i = 0; i < 6; ++i) {  // Every 17 ms
        Audio::i().play("hit", {.key = 1});
        Audio::i().play("hit", {.key = 2});
        Audio::i().update(DT);
    }
    EXPECT_EQ(count("hit", PlayResult::PLAYED), 4U) << "at the start and after 50 ms";
    EXPECT_EQ(count("hit", PlayResult::COOLDOWN), 8U);
}

TEST_F(AudioEvents, TheLoudestHitOfACooldownIsHeard) {
    beginWith(R"(
        hit = { variants = { "steady.wav" }, limit = { cooldown_ms = 40 }, spatial = { near = 5, far = 40 } },
        talk = { variants = { "steady.wav" }, limit = { cooldown_ms = 5000 }, spatial = { near = 5, far = 40 } },
    )");
    Audio::i().play("hit", {.pos = vec2f{37.0F, 0.0F}});
    EXPECT_EQ(play("hit", {.pos = vec2f{0.0F}}), Gains{1.0F}) << "an enemy far away does not hide the one next to the player";
    EXPECT_EQ(play("hit", {.pos = vec2f{37.0F, 0.0F}}), Gains{1.0F});
    const auto far = play("talk", {.pos = vec2f{0.0F, 20.0F}});
    run(10);
    EXPECT_EQ(play("talk", {.pos = vec2f{0.0F}}), far) << "somebody who talks already does not move";
}

TEST_F(AudioEvents, HitsJoinOnlyDuringTheWindow) {
    beginWith(R"(hit = { variants = { "steady.wav" }, limit = { cooldown_ms = 200 }, coalesce = { window_ms = 40 } })");
    play("hit", {});
    run(3);
    EXPECT_EQ(play("hit", {}), Gains{1.0F});
    EXPECT_EQ(count("hit", PlayResult::JOINED), 0U);
    EXPECT_EQ(count("hit", PlayResult::COOLDOWN), 1U);
}

TEST_F(AudioEvents, HitsDoNotJoinASoundThatIsOver) {
    writeSound("tick.wav", steady(480));
    beginWith(R"(tick = { variants = { "tick.wav" }, coalesce = { window_ms = 1000 } })");
    play("tick", {});
    run(3);
    EXPECT_EQ(play("tick", {}).size(), 1U);
}

TEST_F(AudioEvents, ASoundThatNobodyHasHeardStartsNoCooldown) {
    beginWith(R"(hit = { variants = { "steady.wav" }, limit = { instances = 1, cooldown_ms = 1000, steal = "none" }, spatial = {} })");
    {
        const auto loop = Audio::i().start("hit");
        run(1);
        Audio::i().play("hit");
        Audio::i().play("hit", {.pos = vec2f{1'000.0F}});
        run(1);
        EXPECT_EQ(count("hit", PlayResult::LIMIT), 1U);
        EXPECT_EQ(count("hit", PlayResult::TOO_QUIET), 1U);
    }
    EXPECT_EQ(play("hit", {}), Gains{1.0F});
}

TEST_F(AudioEvents, TheRuleOfTheEventSaysWhichVoiceHasToGo) {
    beginWith(R"(
        quietest = { variants = { "steady.wav" }, bus = "ui", limit = { instances = 3, steal = "quietest" } },
        oldest = { variants = { "steady.wav" }, bus = "ui", limit = { instances = 3, steal = "oldest" } },
        none = { variants = { "steady.wav" }, bus = "ui", limit = { instances = 3, steal = "none" } },
    )");
    struct Case {
        std::string event;
        Gains fourth;
        Gains fifth;
        u32 stolen;
        u32 refused;
    };
    for (const auto& [event, fourth, fifth, stolen, refused] : {Case{"quietest", {0.5F, 0.75F, 0.375F}, {0.5F, 0.75F, 0.375F}, 1, 1},
                                                                {"oldest", {0.25F, 0.75F, 0.375F}, {0.75F, 0.375F, 0.125F}, 2, 0},
                                                                {"none", {0.5F, 0.25F, 0.75F}, {0.5F, 0.25F, 0.75F}, 0, 2}}) {
        play(event, {.intensity = 0.5F});
        play(event, {.intensity = 0.25F});
        EXPECT_EQ(play(event, {.intensity = 0.75F}), (Gains{0.5F, 0.25F, 0.75F}));
        EXPECT_EQ(play(event, {.intensity = 0.375F}), fourth) << event;
        EXPECT_EQ(play(event, {.intensity = 0.125F}), fifth) << event;
        EXPECT_EQ(count(event, PlayResult::STOLEN), stolen) << event;
        EXPECT_EQ(count(event, PlayResult::LIMIT), refused) << event;
    }
}

TEST_F(AudioEvents, WhenABusIsFullTheMostImportantOnesAreHeard) {
    beginWith(R"(
        wolf = { variants = { "steady.wav" }, bus = "combat", priority = 10 },
        boss = { variants = { "steady.wav" }, bus = "combat", priority = 20 },
        wind = { variants = { "steady.wav" }, priority = 5 },
        storm = { variants = { "steady.wav" }, priority = 30 },
        click = { variants = { "steady.wav" }, bus = "menu", priority = -5 },
    )");
    play("wolf", {.intensity = 0.5F});
    play("wolf", {.intensity = 0.25F});
    EXPECT_EQ(play("wolf", {.intensity = 0.75F}), (Gains{0.5F, 0.25F, 0.75F}));
    EXPECT_EQ(play("boss", {.intensity = 0.125F}), Gains{0.125F});
    EXPECT_EQ(gains("wolf"), (Gains{0.5F, 0.75F})) << "the quietest of the least important ones had to go";
    EXPECT_EQ(play("wolf", {.intensity = 0.375F}), (Gains{0.5F, 0.75F}));
    EXPECT_EQ(count("wolf", PlayResult::BUS_FULL), 1U);

    EXPECT_EQ(play("wind", {.intensity = 0.5F}), Gains{0.5F}) << "sfx has one more place than combat";
    EXPECT_EQ(play("wind", {.intensity = 1.0F}), Gains{1.0F});
    play("storm", {});
    EXPECT_EQ(play("storm", {}).size(), 2U);
    EXPECT_EQ(gains("wolf"), Gains{0.75F}) << "the limit of a bus counts for those below it too";
    EXPECT_EQ(gains("wolf").size() + gains("boss").size() + gains("storm").size(), 4U);

    ASSERT_EQ(Console::i().run("audio.voices 8"), Result::OK);
    for (int i = 0; i < 20; ++i) {
        Audio::i().play("click");
    }
    EXPECT_EQ(play("click", {}).size(), 21U) << "nothing holds up a protected bus like ui, and those below it";
}

TEST_F(AudioEvents, ThePlayerSaysHowManyCanBeHeardAtOnce) {
    beginWith(R"(hit = { variants = { "steady.wav" }, bus = "music" }, beam = { variants = { "loop.wav" }, bus = "music", priority = 1 })");
    ASSERT_EQ(Console::i().run("audio.voices 8"), Result::OK);
    const auto beam = Audio::i().start("beam");
    run(5);
    EXPECT_EQ(gains("beam").size(), 1U);
    for (int i = 0; i < 10; ++i) {
        Audio::i().play("hit");
    }
    run(1);
    EXPECT_EQ(gains("hit").size(), 8U);
    EXPECT_EQ(gains("beam").size(), 0U);
    ASSERT_EQ(Console::i().run("audio.voices 9"), Result::OK);
    run(1);
    EXPECT_EQ(gains("beam").size(), 1U) << "a loop comes back as soon as there is a place";
}

TEST_F(AudioEvents, AVoiceThatIsStolenFadesOut) {
    writeSound("later.wav", makeSound({.frames = 48'000}, [](u64 frame, u32) { return frame < 20'000 ? 0 : 10'000; }));
    beginWith(R"(old = { variants = { "steady.wav" }, bus = "combat" }, new = { variants = { "later.wav" }, bus = "combat", priority = 101 })");
    play("old", {});
    run(5);
    for (int i = 0; i < 3; ++i) {
        Audio::i().play("new");
    }
    const auto out = run(5);
    EXPECT_NEAR(out.left.front(), 0.5F, 0.001F);
    EXPECT_LT(biggestStep(out.left), 0.001F);
    EXPECT_EQ(out.left.back(), 0.0F);
    EXPECT_EQ(count("old", PlayResult::STOLEN), 1U);
}

TEST_F(AudioEvents, ALoopThatNobodyHearsKeepsItsTime) {
    beginWith(R"(beam = { variants = { "loop.wav" }, spatial = { near = 5, far = 40 } })");
    const auto beam = Audio::i().start("beam", {.pos = vec2f{0.0F}});
    EXPECT_NEAR(frameOf(run(5)), frameAfter(5), 1.0F);
    beam.setPos({100.0F, 0.0F});
    EXPECT_EQ(run(33).left.back(), 0.0F);
    EXPECT_FALSE(Audio::i().voices().at(0).heard);
    beam.setPos({0.0F, 0.0F});
    EXPECT_NEAR(frameOf(run(10)), frameAfter(48), 100.0F) << "2 ms";
}

TEST_F(AudioEvents, ALoopThatStartsFarAwayIsOnItsWayAlready) {
    beginWith(R"(beam = { variants = { "loop.wav" }, pitch = 2, spatial = { near = 5, far = 40 } })");
    const auto beam = Audio::i().start("beam", {.pos = vec2f{100.0F}});
    EXPECT_EQ(peak(run(5).left), 0.0F);
    beam.setPitch(std::numeric_limits<f32>::quiet_NaN());
    run(1);
    beam.setPitch(1.0F);
    beam.setPos({0.0F, 0.0F});
    EXPECT_NEAR(frameOf(run(10)), frameAfter(30), 200.0F) << "a wrong number does no harm for longer than it is there";
}

TEST_F(AudioEvents, TwoLoopsDoNotTakeTurnsWhenTheyAreEquallyLoud) {
    beginWith(R"(fire = { variants = { "steady.wav" }, limit = { instances = 1 } })");
    const auto a = Audio::i().start("fire", {.intensity = 0.5F});
    run(1);
    const auto b = Audio::i().start("fire", {.intensity = 0.51F});
    run(1);
    EXPECT_EQ(gains("fire"), Gains{0.5F}) << "the one that is heard already stays";
    b.setGain(0.6F);
    run(1);
    EXPECT_EQ(gains("fire"), Gains{0.6F});
}

TEST_F(AudioEvents, WhatIsStillToComeDecidesHowImportantASoundIs) {
    writeSound("thunder.wav", makeSound({.frames = 480'000}, [](u64 frame, u32) { return frame < 2'400 ? 20'000 : frame < 40'000 ? 2'000 : 0; }));
    beginWith(R"(hit = { variants = { "steady.wav" }, bus = "ui", limit = { instances = 2 } }, thunder = { variants = { "thunder.wav" } })");
    play("thunder", {});
    run(40);
    EXPECT_EQ(gains("thunder").size(), 1U);
    run(20);
    EXPECT_EQ(gains("thunder").size(), 0U) << "nobody needs a voice for silence";

    writeTable("events", R"(hit = { variants = { "steady.wav" }, limit = { instances = 2 } }, thunder = { variants = { "thunder.wav" }, bus = "combat" })");
    writeTable("buses", R"(combat = { voices = 1 }, sfx = { parent = "combat" })");
    reload({"audio/events.lua", "audio/buses.lua"});
    play("thunder", {});
    run(5);
    EXPECT_EQ(play("hit", {.intensity = 0.3F}), Gains{0.3F}) << "the thunder has become quieter than this hit";
}

TEST_F(AudioEvents, AHandleChangesAndEndsItsSound) {
    beginWith(R"(beam = { variants = { "steady.wav" } }, wave = { variants = { "loop.wav" }, pitch = 0.5 })");
    auto beam = Audio::i().start("beam");
    EXPECT_NEAR(level().x, 0.5F, 0.0001F);
    beam.setGain(0.5F);
    EXPECT_NEAR(level().x, 0.25F, 0.0001F);
    {
        auto other = Audio::i().start("beam", {.intensity = 0.2F});
        beam = std::move(other);
        EXPECT_FALSE(other);  // NOLINT(bugprone-use-after-move)
        EXPECT_NEAR(level().x, 0.1F, 0.0001F) << "the first one has ended";
    }
    EXPECT_NEAR(level().x, 0.1F, 0.0001F);
    beam.reset();
    const auto out = run(20);
    EXPECT_LT(biggestStep(out.left), 0.001F);
    EXPECT_EQ(out.left.back(), 0.0F);

    const auto wave = Audio::i().start("wave");
    wave.setPitch(4.0F);
    EXPECT_NEAR(frameOf(run(4)), 2.0F * (4 * UPDATE - LATENCY - 1), 20.0F) << "together with the pitch of the event it is twice as fast";
    for (const f32 wrong : {0.0F, -1.0F, std::numeric_limits<f32>::quiet_NaN(), std::numeric_limits<f32>::infinity()}) {
        wave.setPitch(wrong);
        wave.setGain(wrong);
        wave.setPos({wrong, 0.0F});
        EXPECT_LE(peak(run(2).left), 1.0F);
    }
}

TEST_F(AudioEvents, AHandleMayLiveLongerThanAudio) {
    beginWith(R"(beam = { variants = { "steady.wav" } })");
    auto old = Audio::i().start("beam");
    audio_.reset();
    old.setPos({1.0F, 2.0F});
    audio_.emplace(Audio::CI{.device = false});
    begin();
    const auto beam = Audio::i().start("beam");
    old.reset();
    EXPECT_NEAR(level().x, 0.5F, 0.0001F) << "it does not end a sound of the next one";
}

TEST_F(AudioEvents, TakeTurnsWithTheirFiles) {
    ThreadRNG::i() = RNG{1};  // By chance, one of the orders could be missing.
    for (const auto* name : {"a.wav", "b.wav", "c.wav"}) {
        writeSound(name, steady(100));
    }
    beginWith(R"(
        shuffle = { variants = { "a.wav", "b.wav", "c.wav" } },
        random = { variants = { "a.wav", "b.wav", "c.wav" }, pick = "random" },
        in_order = { variants = { "a.wav", "b.wav", "c.wav" }, pick = "in_order" },
    )");
    const auto next = [](const std::string& event) {
        Audio::i().play(event);
        Audio::i().update(DT);
        const auto file = std::string{Audio::i().voices().at(0).file};
        run(2);
        return file;
    };
    std::string last;
    std::set<std::string> orders;
    for (int round = 0; round < 50; ++round) {
        const std::array files{next("shuffle"), next("shuffle"), next("shuffle")};
        EXPECT_EQ((std::set{files[0], files[1], files[2]}.size()), 3U) << "each of them comes before the first one comes again";
        EXPECT_NE(files[0], last) << "never twice in a row";
        last = files[2];
        orders.insert(files[0] + files[1] + files[2]);
    }
    EXPECT_EQ(orders.size(), 6U);
    EXPECT_EQ(next("in_order") + next("in_order") + next("in_order") + next("in_order"), "a.wavb.wavc.wava.wav");

    std::map<std::string, int> counts;
    int twice = 0;
    for (int i = 0; i < 200; ++i) {
        const auto file = next("random");
        ++counts[file];
        twice += file == last ? 1 : 0;
        last = file;
    }
    EXPECT_GT(std::min({counts["a.wav"], counts["b.wav"], counts["c.wav"], twice}), 25);
}

TEST_F(AudioEvents, WaitWhileTheirBusIsPaused) {
    beginWith(R"(
        hit = { variants = { "steady.wav" }, bus = "combat" },
        wave = { variants = { "loop.wav" } },
        click = { variants = { "steady.wav" }, bus = "ui" },
    )");
    Audio::i().play("hit", {.intensity = 0.5F});
    run(5);
    Audio::i().setSnapshot("paused", true);
    run(20);
    Audio::i().play("hit");
    const auto wave = Audio::i().start("wave");
    EXPECT_EQ(level(100), vec2f(0.0F));
    EXPECT_EQ(play("click", {}).size(), 1U);
    EXPECT_EQ(count("hit", PlayResult::PAUSED), 1U);
    EXPECT_EQ(gains("wave").size(), 0U);
    Audio::i().setSnapshot("paused", false);
    run(1);
    EXPECT_EQ(gains("hit"), Gains{0.5F}) << "it goes on, and the one from the pause does not come later";
    EXPECT_LT(Audio::i().voices().at(1).seconds, 0.1F) << "a loop begins after the pause";
}

TEST_F(AudioEvents, EndWhenThePlayerLeavesAPausedGame) {
    beginWith(R"(hit = { variants = { "steady.wav" } }, wave = { variants = { "loop.wav" } }, click = { variants = { "steady.wav" }, bus = "ui" })");
    Audio::i().play("hit");
    const auto wave = Audio::i().start("wave");
    run(5);
    Audio::i().setSnapshot("paused", true);
    run(20);
    EXPECT_EQ(play("click", {}).size(), 1U);
    Audio::i().play("hit");
    Audio::i().play("click");
    Audio::i().stopOneShots();
    Audio::i().setSnapshot("paused", false);
    run(1);
    EXPECT_EQ(gains("hit").size(), 0U);
    EXPECT_EQ(gains("click").size(), 2U) << "the button that has done this";
    EXPECT_EQ(gains("wave").size(), 1U) << "somebody still has it";
}

TEST_F(AudioEvents, ThatHappenWithoutASoundCardAreNotHeardLater) {
    writeSound("tick.wav", steady(as<u64>(UPDATE) * 6, 0.02F));
    beginWith(R"(tick = { variants = { "tick.wav" }, bus = "ui" }, wave = { variants = { "steady.wav" }, volume = 0.5 })");
    const auto wave = Audio::i().start("wave");
    for (int i = 0; i < 100; ++i) {  // Nobody asks the mixer for sound. There is never more than one of them.
        if (i % 6 == 0) {
            Audio::i().play("tick");
        }
        Audio::i().update(DT);
    }
    const f32 wave_level = 0.25F;
    const f32 loudest = peak(run(10).left);
    EXPECT_GE(loudest, wave_level);
    EXPECT_LE(loudest, wave_level + (4 * 0.02F)) << "only the ones of the last moment";
    EXPECT_NEAR(level().x, wave_level, 0.0001F);
}

TEST_F(AudioEvents, ALoopThatWasCutOutOfAWaveBeginsWithoutAJump) {
    const auto wave = [](u64 frame, u32) { return as<i16>(std::lround(16'000.0 * std::cos(as<f64>(frame) * std::numbers::pi / 600.0))); };
    writeSound("cut.wav", makeSound({.frames = 12'000}, wave));
    writeSound("intro.wav", makeSound({.frames = 12'000, .loop_start = 1'200}, wave));
    beginWith(R"(cut = { variants = { "cut.wav" } }, intro = { variants = { "intro.wav" } })");
    {
        const auto cut = Audio::i().start("cut");
        EXPECT_LT(biggestStep(run(5).left), 0.005F);
    }
    run(20);
    const auto intro = Audio::i().start("intro");
    EXPECT_GT(biggestStep(run(1).left), 0.4F) << "one with an intro has a start of its own";
}

TEST_F(AudioEvents, MakeRoomForThemselves) {
    writeTable("music", R"(forest = { stems = { base = "steady.wav" }, volume = 0.5 })");
    beginWith(R"(boss = { variants = { "steady.wav" }, spatial = { near = 5, far = 40 }, duck = { bus = "music", gain_db = -6.0206 } })");
    Audio::i().music().play("forest");
    EXPECT_NEAR(level(40).x, 0.25F, 0.0001F);
    {
        const auto boss = Audio::i().start("boss", {.pos = vec2f{100.0F}});
        EXPECT_NEAR(level().x, 0.25F, 0.0001F) << "it is far away";
        boss.setPos({0.0F, 0.0F});
        boss.setGain(0.1F);
        EXPECT_NEAR(level().x, 0.125F + 0.05F, 0.0001F);
    }
    EXPECT_NEAR(level(40).x, 0.25F, 0.0001F);
}

TEST_F(AudioEvents, TakeNamesInEveryForm) {
    beginWith(R"(hit = { variants = { "steady.wav" } }, ["hit.crit"] = { variants = { "steady.wav" } })");
    static_assert(EventName{"hit"}.hash() != EventName{"hit.crit"}.hash());
    for (const bool is_crit : {true, false}) {
        Audio::i().play(is_crit ? "hit.crit" : "hit");
    }
    Audio::i().play(std::string{"hit"});
    Audio::i().play(std::string_view{"hit"});
    Audio::i().update(DT);
    EXPECT_EQ(gains("hit").size(), 3U);
    EXPECT_EQ(gains("hit.crit").size(), 1U);
}

TEST_F(AudioEvents, TellOnceThatANameIsWrong) {
    beginWith(R"(["combat.enemy_hurt"] = { variants = { "steady.wav" } })");
    for (int i = 0; i < 3; ++i) {
        Audio::i().play("combat.enemy_hrt");
        const auto voice = Audio::i().start("combat.enemy_hrt");
        EXPECT_EQ(peak(run(1).left), 0.0F);
    }
    EXPECT_EQ(takeError(), R"(there is no event "combat.enemy_hrt", did you mean "combat.enemy_hurt"?)");
}

TEST_F(AudioEvents, PlayWithoutTheFilesThatAreMissingOrDamaged) {
    writeSound("good.wav", steady(100));
    std::ofstream{dir_ / "game" / "bad.wav"} << "this is no sound";
    writeTable("events", R"(some = { variants = { "good.wav", "bad.wav", "gone.wav" } }, none = { variants = { "bad.wav" } })");
    Audio::i().setLua(&lua_);
    EXPECT_EQ(takeError(), R"(audio/events.lua:1: events.some.variants[3]: there is no file "gone.wav", did you mean "good.wav"?)");
    Audio::i().update(DT);
    for (int i = 0; i < 5; ++i) {
        Audio::i().play("some");
        Audio::i().play("none");
        run(2);
    }
    EXPECT_EQ(count("some", PlayResult::PLAYED), 5U);
    EXPECT_EQ(count("none", PlayResult::NO_SOUND), 5U);

    writeSound("bad.wav", steady(100));
    reload({"bad.wav"});
    Audio::i().play("none");
    run(1);
    EXPECT_EQ(count("none", PlayResult::PLAYED), 1U) << "somebody has repaired it";
}

TEST_F(AudioEvents, ANewTableCountsForWhatPlays) {
    writeSound("half.wav", longSteady(0.25F));
    beginWith(R"(hit = { variants = { "steady.wav" } }, beam = { variants = { "steady.wav" } })");
    Audio::i().play("hit", {.intensity = 0.5F});
    const auto beam = Audio::i().start("beam", {.intensity = 0.5F});
    EXPECT_NEAR(level().x, 0.5F, 0.0001F);

    writeTable("events", R"(hit = { variants = { "half.wav" }, volume = 0.5 }, beam = { variants = { "half.wav" }, volume = 1.5 })");
    reload({"audio/events.lua"});
    auto out = run(20);
    EXPECT_LT(biggestStep(out.left), 0.001F);
    EXPECT_NEAR(out.left.back(), (0.5F * 0.25F) + (0.25F * 0.75F), 0.0001F) << "a loop changes to the new file, a hit ends with the one it has";
    Audio::i().play("hit", {.intensity = 0.5F});
    EXPECT_NEAR(level().x, 0.3125F + (0.25F * 0.25F), 0.0001F);

    writeTable("events", R"(hit = { variants = { "half.wav" }, volume = 0 })");
    reload({"audio/events.lua"});
    out = run(20);
    EXPECT_LT(biggestStep(out.left), 0.001F);
    EXPECT_EQ(out.left.back(), 0.0F);

    writeTable("events", R"(beam = { variants = { "half.wav" } })");
    reload({"audio/events.lua"});
    EXPECT_NEAR(level().x, 0.125F, 0.0001F) << "the loop is still wanted";
}

TEST_F(AudioEvents, ANewSoundFileCountsFromTheNextStartOn) {
    beginWith(R"(hit = { variants = { "steady.wav" } }, beam = { variants = { "loop.wav" } })");
    Audio::i().play("hit", {.intensity = 0.1F});
    const auto beam = Audio::i().start("beam");
    run(5);
    writeSound("steady.wav", longSteady(0.25F));
    writeSound("loop.wav", steady(24'000, 0.2F));
    reload({"steady.wav", "loop.wav"});
    EXPECT_NEAR(level().x, (0.5F * 0.1F) + 0.2F, 0.0001F) << "a loop goes on with the new one";
    Audio::i().play("hit", {.intensity = 0.1F});
    EXPECT_NEAR(level().x, 0.05F + 0.2F + 0.025F, 0.0001F);

    const Quiet quiet;
    std::ofstream{dir_ / "game" / "loop.wav"} << "somebody is still writing it";
    reload({"loop.wav"});
    EXPECT_NEAR(level().x, 0.275F, 0.0001F) << "the old one is better than none";
}

TEST_F(AudioEvents, AThousandCallsAreCheap) {
    beginWith(R"(hit = {
        variants = { "steady.wav" }, limit = { instances = 4, cooldown_ms = 40 }, coalesce = {}, spatial = { near = 5, far = 40 },
    })");
    std::chrono::duration<f64, std::milli> best{1e9};
    for (int i = 0; i < 20; ++i) {
        const auto start = std::chrono::steady_clock::now();
        for (int hit = 0; hit < 1'000; ++hit) {
            Audio::i().play("hit", {.pos = vec2f{as<f32>(hit % 40), 1.0F}, .key = as<u64>(hit % 5)});
        }
        Audio::i().update(DT);
        best = std::min<std::chrono::duration<f64, std::milli>>(best, std::chrono::steady_clock::now() - start);
        run(6);
    }
    fmt::print("1000 hits in one update take {:.3f} ms\n", best.count());
}
