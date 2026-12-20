#include <algorithm>
#include <limits>

#include "GameAudio.h"

using namespace mle::audio;

namespace {
class AudioMusic : public GameAudio {
  protected:
    /// A bar of "forest" has 7200 frames.
    static constexpr std::string_view TABLE = R"(
        forest = {
            volume = 0.5, bpm = 400, beats = 1,
            stems = { base = "base.wav", combat = "combat.wav", danger = "danger.wav" },
            states = { explore = { base = 1, combat = "fight", danger = "fear" }, picker = { base = 0.5 }, menu = { base = 0.5 } },
        },
        cave = { stems = { base = "cave.wav" }, states = { deep = { base = 0.5 } } },
        walk = { stems = { base = "walk.wav" } },
        march = { bpm = 400, beats = 1, stems = { base = "walk.wav" } },
    )";
    static constexpr f32 FOREST = 0.5F * 0.35F;

    void SetUp() override {
        GameAudio::SetUp();
        writeSound("base.wav", steady(20'000, 0.1F));
        writeSound("combat.wav", steady(20'000, 0.2F));
        writeSound("danger.wav", steady(20'000, 0.05F));
        writeSound("cave.wav", steady(20'000, 0.3F));
        writeSound("walk.wav", steps(1.0F));
        writeTable("music", TABLE);
    }

    static mle::audio::Music& music() { return Audio::i().music(); }

    /// Gets higher from the start to the end, so a sample says where it is.
    static Sound steps(f32 sign) {
        return makeSound({.frames = 96'000}, [sign](u64 frame, u32) { return as<i16>(sign * as<f32>(frame / 4)); });
    }
    static f32 frameOf(f32 sample) { return sample * 32'768.0F * 4.0F; }
};
}  // namespace

TEST_F(AudioMusic, AStateSaysHowLoudEachStemIs) {
    begin();
    music().play("forest");
    EXPECT_NEAR(level(40).x, FOREST, 0.0001F) << "all of them, until somebody says something else";
    music().setState("explore");
    EXPECT_NEAR(level(40).x, 0.5F * 0.1F, 0.0001F);
    music().setParam("fight", 0.5F);
    EXPECT_NEAR(level(40).x, 0.5F * (0.1F + 0.1F), 0.0001F);
    music().setParam("fight", std::numeric_limits<f32>::quiet_NaN());
    EXPECT_NEAR(level(40).x, 0.5F * 0.1F, 0.0001F) << "what is no number is 0";
    music().setState("picker", 0.0F);
    EXPECT_NEAR(level(2).x, 0.5F * 0.05F, 0.0001F) << "a state can change at once";
    music().play("cave");
    EXPECT_NEAR(level(40).x, 0.3F, 0.0001F) << "a track without this state plays everything";
    music().play("forest");
    EXPECT_NEAR(level(40).x, 0.5F * 0.05F, 0.0001F) << "it is still there";
    music().setState("");
    EXPECT_NEAR(level(40).x, FOREST, 0.0001F);
}

TEST_F(AudioMusic, ParametersMayChangeInSteps) {
    begin();
    music().setState("explore");
    music().play("forest");
    f32 last = level(40).x;
    for (int i = 0; i < 40; ++i) {
        music().setParam("fight", as<f32>(i % 7) / 6.0F);
        music().setParam("fear", as<f32>(i % 2));
        const auto out = run(1);
        EXPECT_LT(std::max(biggestStep(out.left), std::abs(out.left.front() - last)), 0.0002F);
        last = out.left.back();
    }
}

TEST_F(AudioMusic, AParameterThatChangesAllTheTimeIsFollowed) {
    begin();
    music().setState("explore");
    music().play("forest");
    run(40);
    for (int i = 0; i <= 240; ++i) {  // Up and down again, each in two seconds
        const f32 fight = 1.0F - std::abs((as<f32>(i) / 120.0F) - 1.0F);
        music().setParam("fight", fight);
        EXPECT_NEAR(level(1).x, 0.5F * (0.1F + (0.2F * fight)), 0.5F * 0.2F * 0.12F) << "never more than 200 ms behind";
    }
}

TEST_F(AudioMusic, AStateFadesInItsTimeWhateverTheParametersDo) {
    begin();
    music().play("forest");
    run(40);
    music().setState("explore", 1'000.0F);
    for (int i = 0; i < 61; ++i) {
        music().setParam("fear", as<f32>(i % 2) / 100.0F);
        run(1);
    }
    EXPECT_NEAR(level(1).x, 0.5F * 0.1F, 0.002F) << "only the stem \"base\" is left, and a little of \"danger\"";

    music().setState("picker", 10'000.0F);
    run(10);
    music().setState("menu", 0.0F);
    EXPECT_NEAR(level(2).x, 0.5F * 0.05F, 0.0001F) << "the last one says how long it takes, also when it sounds the same";
}

TEST_F(AudioMusic, WhatIsHeardFollowsTheGameWhileTheNextTrackWaits) {
    begin();
    music().setState("explore");
    music().setParam("fight", 1.0F);
    music().play("forest");
    run(40);
    writeSound("base.wav", steady(200'000, 0.1F));
    writeSound("combat.wav", steady(200'000, 0.2F));
    writeSound("danger.wav", steady(200'000, 0.05F));
    reload({"base.wav", "combat.wav", "danger.wav"});
    EXPECT_NEAR(level(40).x, 0.5F * 0.3F, 0.0001F);
    music().play("cave", {.sync = MusicSync::LOOP});
    music().setParam("fight", 0.0F);
    EXPECT_NEAR(level(40).x, 0.5F * 0.1F, 0.0001F) << "the fight is over";
}

TEST_F(AudioMusic, NextTrackComesWithoutAGap) {
    begin();
    music().play("forest");
    run(40);
    music().play("cave", {.crossfade_ms = 200});
    const auto out = run(40);
    EXPECT_GE(std::ranges::min(out.left), FOREST - 0.0001F);
    EXPECT_LT(biggestStep(out.left), 0.0002F);
    EXPECT_NEAR(out.left.back(), 0.3F, 0.0001F);
    EXPECT_EQ(music().track(), "cave");
}

TEST_F(AudioMusic, NextTrackCanWaitForABar) {
    begin();
    music().play("forest", {.crossfade_ms = 0});
    auto out = run(12).left;  // One bar and a third
    music().play("cave", {.crossfade_ms = 0, .sync = MusicSync::BAR});
    std::ranges::copy(run(20).left, std::back_inserter(out));
    const auto change = std::ranges::find_if(out.begin() + LATENCY + 1, out.end(), [](f32 sample) { return std::abs(sample - FOREST) > 0.001F; });
    EXPECT_EQ(change - out.begin(), (2UZ * 7'200) + LATENCY);
    EXPECT_NEAR(out.back(), 0.3F, 0.0001F);
}

TEST_F(AudioMusic, TheGameCanMoveToTheBeat) {
    begin();
    EXPECT_EQ(music().beat(), 0.0) << "without music";
    music().play("march", {.crossfade_ms = 0});
    f64 last = 0.0;
    for (i32 i = 0; i < 20; ++i) {
        const f32 frame = frameOf(run(5).left.back());
        EXPECT_NEAR(music().beat(), frame / 7'200.0F, 0.3F) << "what is heard now";
        EXPECT_GT(music().beat(), last);
        last = music().beat();
    }
    run(60);
    EXPECT_LT(music().beat(), last) << "each time around begins with the first beat";
    music().play("walk", {.crossfade_ms = 0});
    run(20);
    EXPECT_EQ(music().beat(), 0.0) << "nobody knows how fast it is";
}

TEST_F(AudioMusic, GoesOnWhenTheSameTrackIsWanted) {
    begin();
    music().play("walk", {.crossfade_ms = 0});
    run(10);
    music().play("walk");
    EXPECT_NEAR(frameOf(run(10).left.back()), 20 * UPDATE - LATENCY, 5.0F);
    music().stop(100.0F);
    const auto out = run(10);
    EXPECT_LT(biggestStep(out.left), 0.001F);
    EXPECT_EQ(out.left.back(), 0.0F);
    EXPECT_EQ(music().track(), "");
    music().play("walk", {.crossfade_ms = 0});
    EXPECT_NEAR(frameOf(run(10).left.back()), 10 * UPDATE - LATENCY, 5.0F) << "from the start";
}

TEST_F(AudioMusic, GoesOnWhenTheOtherTrackHasNotBegunYet) {
    begin();
    music().play("march", {.crossfade_ms = 0});
    run(19);  // Two bars and a bit
    music().play("cave", {.sync = MusicSync::BAR});
    run(1);
    music().play("march", {.sync = MusicSync::BAR});
    EXPECT_NEAR(frameOf(run(20).left.back()), 40 * UPDATE - LATENCY, 100.0F);
}

TEST_F(AudioMusic, AllStemsOfASingleFileAreHeard) {
    writeSound("both.wav", makeSound({.channels = 2, .frames = 20'000, .stems = {"a", "b"}}, [](u64, u32 channel) { return channel == 0 ? 4'096 : 8'192; }));
    writeTable("music", R"(both = { stems = { all = "both.wav" } })");
    begin();
    music().play("both");
    EXPECT_NEAR(level(40).x, 0.375F, 0.0001F);
}

TEST_F(AudioMusic, AWrongNameChangesNothing) {
    begin();
    music().setState("explore");
    music().play("forest");
    run(40);
    music().play("forst");
    EXPECT_EQ(takeError(), R"(there is no music "forst", did you mean "forest"?)");
    music().setState("piker");
    EXPECT_EQ(takeError(), R"(there is no state of the music "piker", did you mean "picker"?)");
    music().setParam("figt", 1.0F);
    EXPECT_EQ(takeError(), R"(there is no parameter of the music "figt", did you mean "fight"?)");
    EXPECT_NEAR(level(40).x, 0.5F * 0.1F, 0.0001F);
}

TEST_F(AudioMusic, PlaysTheStemsThatAreThere) {
    writeTable("music", R"(
        forest = { stems = { base = "base.wav", combat = "missing.wav", danger = "danger.wav" }, states = { explore = { base = 1, danger = 1 } } },
        cave = { stems = { base = "late.wav" } },
    )");
    Audio::i().setLua(&lua_);
    EXPECT_EQ(lua_.errors().size(), 2U);
    music().setState("explore");
    music().play("forest");
    EXPECT_NEAR(level(40).x, 0.15F, 0.0001F);
    music().play("cave");
    EXPECT_EQ(level(40).x, 0.0F);
    writeSound("late.wav", steady(20'000, 0.3F));
    reload({"late.wav"});
    EXPECT_NEAR(level(40).x, 0.3F, 0.0001F) << "now it is there";
}

TEST_F(AudioMusic, KeepsWhatTheGameHasSaidWhenTheTableChanges) {
    begin();
    music().setState("explore");
    music().setParam("fight", 0.5F);
    writeTable("music", R"(forest = {
        stems = { base = "base.wav", combat = "combat.wav" },
        states = { explore = { combat = "fight" }, picker = {} },
    })");
    reload({"audio/music.lua"});
    music().play("forest");
    EXPECT_NEAR(level(40).x, 0.5F * 0.2F, 0.0001F);
}

TEST_F(AudioMusic, GoesOnAtItsPlaceWhenItsFilesChange) {
    begin();
    music().play("walk", {.crossfade_ms = 0});
    run(20);
    writeSound("walk.wav", steps(-1.0F));
    reload({"walk.wav"});
    EXPECT_NEAR(frameOf(-run(20).left.back()), 40 * UPDATE - LATENCY, 100.0F);
}

TEST_F(AudioMusic, GoesOnAtItsPlaceAfterADamagedFile) {
    begin();
    music().play("walk", {.crossfade_ms = 0});
    run(20);
    std::ofstream{dir_ / "game/walk.wav", std::ios::binary} << "RIFF";
    {
        const Quiet quiet;
        reload({"walk.wav"});
        run(20);
    }
    writeSound("walk.wav", steps(-1.0F));
    reload({"walk.wav"});
    EXPECT_NEAR(frameOf(-run(20).left.back()), 40 * UPDATE - LATENCY, 100.0F);
}

TEST_F(AudioMusic, OnlyWhatIsNewInTheTableChanges) {
    begin();
    music().play("walk", {.crossfade_ms = 0});
    run(20);
    writeTable("music", R"(walk = { stems = { base = "walk.wav" }, volume = 0.5 }, cave = { stems = { base = "cave.wav" } })");
    reload({"audio/music.lua"});
    EXPECT_NEAR(frameOf(run(20).left.back() * 2.0F), 40 * UPDATE - LATENCY, 5.0F) << "it was not started again";
    writeTable("music", R"(walk = { stems = { base = "walk.wav" }, bus = "ui" }, cave = { stems = { base = "cave.wav" } })");
    reload({"audio/music.lua"});
    EXPECT_NEAR(frameOf(run(20).left.back()), 60 * UPDATE - LATENCY, 100.0F) << "another bus, but at the same place";
    ASSERT_EQ(Console::i().run("audio.volume.music 0"), Result::OK);
    EXPECT_GT(level().x, 0.0F);
    writeTable("music", R"(walk = { stems = { base = "cave.wav" }, bus = "ui" })");
    reload({"audio/music.lua"});
    EXPECT_NEAR(level(40).x, 0.3F, 0.0001F) << "another file";
    writeTable("music", R"(cave = { stems = { base = "cave.wav" } })");
    reload({"audio/music.lua"});
    EXPECT_EQ(level(40).x, 0.0F);
    EXPECT_EQ(music().track(), "");
}
