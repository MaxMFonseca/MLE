#include <chrono>
#include <random>
#include <thread>

#include "AudioTest.h"
#include "mle/core/Allocations.h"

using namespace mle::audio;
using namespace std::chrono_literals;

namespace {
constexpr f32 SCALE = 1.0F / 32'768.0F;
constexpr f32 MS = 48.0F;  // Frames.

/// The fastest that something may change for a value that goes to 0 in 10 ms.
constexpr f32 GENTLE = 0.0034F;

f32 sampleOf(const Sound& sound, u64 frame, u32 channel = 0) {
    return as<f32>(sound.samples[(frame * sound.info.channels) + channel]) * SCALE;
}
}  // namespace

TEST(Mixer, IsExactlySilentWithoutVoices) {
    Mixer mixer;
    const auto out = render(mixer, 1'000);
    EXPECT_EQ(out.left, std::vector<f32>(1'000, 0.0F));
    EXPECT_EQ(out.right, std::vector<f32>(1'000, 0.0F));
}

TEST(Mixer, PlaysASoundAsItIsAndEnds) {
    auto sound = makeSound({.channels = 2, .frames = 1'000}, numbered);
    sound.samples.resize(4'000, 1'234);  // What is in the memory behind it must not be heard.
    Mixer mixer;
    const auto id = mixer.start({.sound = &sound});
    EXPECT_TRUE(mixer.isPlaying(id));
    mixer.update();
    const auto out = render(mixer, 1'200);
    for (u64 i = 0; i < 1'000; ++i) {
        ASSERT_EQ(out.left[LATENCY + i], sampleOf(sound, i, 0)) << i;
        ASSERT_EQ(out.right[LATENCY + i], sampleOf(sound, i, 1)) << i;
    }
    EXPECT_EQ(peak(std::span{out.left}.subspan(LATENCY + 1'000)), 0.0F);
    mixer.update();
    EXPECT_FALSE(mixer.isPlaying(id));
}

TEST(Mixer, OneChannelComesFromBothSides) {
    const auto sound = steady(10'000);
    Mixer mixer;
    mixer.start({.sound = &sound, .gain = {1.0F, 0.25F}});
    mixer.update();
    const auto out = render(mixer, 1'000);
    EXPECT_EQ(out.left.back(), 0.5F);
    EXPECT_EQ(out.right.back(), 0.125F);
}

TEST(Mixer, NothingJumps) {
    const auto sound = steady(100'000);
    Mixer mixer;
    const auto id = mixer.start({.sound = &sound, .fade_ms = 100.0F});
    mixer.update();
    const auto fade_in = render(mixer, as<usize>(105 * MS));
    EXPECT_EQ(fade_in.left.back(), 0.5F);
    EXPECT_LT(biggestStep(fade_in.left), GENTLE / 10.0F * 0.5F);

    mixer.setGain(id, {0.0F, 2.0F}, 0.0F);
    mixer.update();
    const auto change = render(mixer, as<usize>(15 * MS));
    EXPECT_EQ(change.left.back(), 0.0F);
    EXPECT_NEAR(change.right.back(), 0.891F, 0.12F) << "the limiter has something to do";
    EXPECT_LT(biggestStep(change.left), GENTLE * 0.5F);
    EXPECT_LT(biggestStep(change.right), GENTLE);

    mixer.setGain(id, {1.0F, 1.0F});
    mixer.update();
    render(mixer, 48'000);
    mixer.stop(id);
    mixer.update();
    const auto end = render(mixer, as<usize>(15 * MS));
    EXPECT_EQ(end.left.front(), 0.5F);
    EXPECT_EQ(end.left.back(), 0.0F);
    EXPECT_LT(biggestStep(end.left), GENTLE * 0.5F);
    mixer.update();
    EXPECT_FALSE(mixer.isPlaying(id));
}

TEST(Mixer, StartsInTheMiddleWithoutAJump) {
    const auto sound = steady(10'000);
    Mixer mixer;
    mixer.start({.sound = &sound, .start = 5'000});
    mixer.update();
    const auto out = render(mixer, 1'000);
    EXPECT_LT(biggestStep(out.left), GENTLE * 0.5F);
    EXPECT_EQ(out.left.back(), 0.5F);
}

TEST(Mixer, WhatIsSetBeforeTheStartCountsFromTheFirstSample) {
    const auto sound = steady(10'000);
    Mixer mixer;
    const auto id = mixer.start({.sound = &sound});
    mixer.setGain(id, vec2f{0.25F}, 1'000.0F);
    mixer.setStems(id, std::array{0.5F}, 1'000.0F);
    mixer.update();
    EXPECT_EQ(render(mixer, 1'000).left[LATENCY], 0.0625F);
}

TEST(Mixer, StoppingTwiceCanOnlyBeFaster) {
    const auto sound = steady(100'000);
    Mixer mixer;
    const auto slower = mixer.start({.sound = &sound});
    const auto faster = mixer.start({.sound = &sound});
    mixer.update();
    render(mixer, 1'000);
    mixer.stop(slower, 100.0F);
    mixer.stop(faster, 1'000.0F);
    mixer.update();
    render(mixer, 1'000);
    mixer.stop(slower, 1'000.0F);
    mixer.stop(faster, 50.0F);
    mixer.update();
    const auto out = render(mixer, as<usize>(100 * MS));
    EXPECT_LT(biggestStep(out.left), GENTLE);
    mixer.update();
    EXPECT_FALSE(mixer.isPlaying(slower));
    EXPECT_FALSE(mixer.isPlaying(faster));
}

TEST(Mixer, ASoundOfAnotherRateKeepsItsTone) {
    for (const f64 hz : {100.0, 1'000.0, 10'000.0}) {
        const auto sound = tone(hz, 44'100, 22'050);
        const auto same = tone(hz, MIX_RATE, 24'000);
        Mixer mixer;
        const auto id = mixer.start({.sound = &sound});
        mixer.update();
        const auto out = render(mixer, 23'900);
        mixer.update();
        EXPECT_TRUE(mixer.isPlaying(id));
        const auto level = measureTone(std::span{out.left}.subspan(200), hz);
        EXPECT_NEAR(level.volume, 0.5, 0.005) << hz;
        EXPECT_LT(level.rest_db, -75.0) << hz;
        for (usize i = 100; i < 23'000; ++i) {
            ASSERT_NEAR(out.left[LATENCY + i], sampleOf(same, i), 0.001F) << hz << " at " << i << ", it comes neither earlier nor later";
        }
        render(mixer, 200);
        mixer.update();
        EXPECT_FALSE(mixer.isPlaying(id)) << "it is half a second long";
    }
}

TEST(Mixer, PitchMakesATonePlayFaster) {
    const auto low = tone(1'000.0, 48'000, 48'000);
    const auto high = tone(16'000.0, 48'000, 48'000);
    Mixer mixer;
    mixer.start({.sound = &low, .gain = {1.0F, 0.0F}, .pitch = 2.0F});
    mixer.start({.sound = &high, .gain = {0.0F, 1.0F}, .pitch = 2.0F});
    mixer.update();
    const auto out = render(mixer, 20'000);
    const auto level = measureTone(std::span{out.left}.subspan(200), 2'000.0);
    EXPECT_NEAR(level.volume, 0.5, 0.005);
    EXPECT_LT(level.rest_db, -75.0);
    EXPECT_LT(peak(std::span{out.right}.subspan(200)), 0.05F) << "32000 Hz do not exist here, and should not come back as something else";
}

TEST(Mixer, PitchChangesWithoutAJump) {
    const auto sound = tone(100.0, 48'000, 200'000);
    Mixer mixer;
    const auto id = mixer.start({.sound = &sound});
    mixer.update();
    render(mixer, 1'000);
    Output all;
    for (const f32 pitch : {0.5F, 1.0F, 1.5F, 3.0F, 1.0F}) {
        mixer.setPitch(id, pitch);
        mixer.update();
        const auto out = render(mixer, 3'000);
        all.left.insert(all.left.end(), out.left.begin(), out.left.end());
    }
    EXPECT_LT(biggestStep(all.left), 0.5F * 2.0F * std::numbers::pi_v<f32> * 300.0F / 48'000.0F * 1.01F) << "no more than the fastest tone itself";
}

TEST(Mixer, LoopsWithoutASeam) {
    const auto sound = makeSound({.channels = 2, .frames = 9'000, .loop_start = 1'001, .loop_end = 7'003}, numbered);
    // The same without a loop.
    const auto unrolled =
        makeSound({.channels = 2, .frames = 30'000}, [&](u64 frame, u32 channel) { return numbered(sound.info.loopedFrame(frame), channel); });
    for (const f32 pitch : {1.0F, 0.9F}) {
        Mixer looping;
        Mixer straight;
        const auto id = looping.start({.sound = &sound, .pitch = pitch, .loop = true});
        straight.start({.sound = &unrolled, .pitch = pitch});
        looping.update();
        straight.update();
        const auto a = render(looping, 24'000);
        const auto b = render(straight, 24'000);
        EXPECT_EQ(a.left, b.left) << pitch;
        EXPECT_EQ(a.right, b.right) << pitch;
        EXPECT_NEAR(as<f64>(looping.position(id)), as<f64>(sound.info.loopedFrame(as<u64>(24'000 * pitch))), as<f64>(BLOCK)) << pitch;
    }
}

TEST(Mixer, StemsHaveAGainOfTheirOwn) {
    const auto sound = makeSound({.channels = 4, .frames = 100'000, .stems = {"calm", "fight"}}, [](u64, u32 channel) { return as<i16>(1'024U << channel); });
    Mixer mixer;
    const auto id = mixer.start({.sound = &sound, .stems = {1.0F, 0.0F}});
    mixer.update();
    EXPECT_EQ(render(mixer, 1'000).left.back(), 1'024 * SCALE);
    mixer.setStems(id, std::array{0.5F, 1.0F}, 20.0F);
    mixer.update();
    const auto out = render(mixer, 2'000);
    EXPECT_EQ(out.left.back(), (512 + 4'096) * SCALE);
    EXPECT_EQ(out.right.back(), (1'024 + 8'192) * SCALE);
    EXPECT_LT(biggestStep(out.left), GENTLE);
}

TEST(Mixer, ACrossfadeStaysEquallyLoud) {
    const auto sound = steady(200'000);
    Mixer mixer;
    const auto old = mixer.start({.sound = &sound, .gain = {1.0F, 0.0F}});
    mixer.update();
    render(mixer, 1'000);
    mixer.start({.sound = &sound, .gain = {0.0F, 1.0F}, .fade_ms = 200.0F, .take_over = {.from = old, .fade_ms = 200.0F}});
    mixer.update();
    const auto out = render(mixer, as<usize>(250 * MS));
    for (usize i = 0; i < out.left.size(); ++i) {
        ASSERT_NEAR(std::hypot(out.left[i], out.right[i]), 0.5F, 0.001F) << i;
    }
    EXPECT_EQ(out.left.back(), 0.0F);
    EXPECT_EQ(out.right.back(), 0.5F);
}

TEST(Mixer, MusicTakesOverExactlyAtABar) {
    auto old = steady(100'000);
    const auto next = makeSound({.frames = 50'000}, numbered);
    struct Case {
        u32 rate;
        usize played;
        u32 bar;
        usize start;
    };
    for (const auto& [rate, played, bar, start] : {Case{48'000, 1'000, 5'003, 5'003},
                                                   {48'000, 20 * BLOCKS, 10 * BLOCKS, 20 * BLOCKS},
                                                   {48'000, 21 * BLOCKS, 10 * BLOCKS, 30 * BLOCKS},
                                                   {44'100, 1'000, 1'920, 1'920}}) {
        old.info.rate = rate;
        Mixer mixer;
        const auto id = mixer.start({.sound = &old, .gain = {1.0F, 0.0F}, .loop = true});
        mixer.update();
        render(mixer, played);
        mixer.start({.sound = &next, .gain = {0.0F, 1.0F}, .take_over = {.from = id, .sync = MusicSync::BAR, .bar_ms = bar / 48.0}});
        mixer.update();
        const auto out = render(mixer, 10'000);
        const usize first = start + LATENCY - played;
        EXPECT_EQ(peak(std::span{out.right}.first(first)), 0.0F) << bar;
        EXPECT_FLOAT_EQ(out.left[first], 0.5F) << bar;
        for (usize i = 0; i < 1'000; ++i) {
            ASSERT_EQ(out.right[first + i], sampleOf(next, i)) << bar << " " << i;
        }
        EXPECT_EQ(out.left.back(), 0.0F) << bar;
    }
}

TEST(Mixer, MusicTakesOverExactlyAtTheEndOfALoop) {
    const auto looping = makeSound({.frames = 20'000, .loop_start = 2'000, .loop_end = 9'999}, numbered);
    const auto next = makeSound({.frames = 50'000}, numbered);
    for (const bool loop : {true, false}) {
        for (const auto sync : {MusicSync::LOOP, MusicSync::BAR}) {
            Mixer mixer;
            const auto id = mixer.start({.sound = &looping, .gain = {1.0F, 0.0F}, .loop = loop});
            mixer.update();
            render(mixer, 12'000);  // The second round.
            // The end cuts the last bar short.
            mixer.start({.sound = &next, .gain = {0.0F, 1.0F}, .take_over = {.from = id, .sync = sync, .bar_ms = 100'000.0}});
            mixer.update();
            const auto out = render(mixer, 12'000);
            const usize start = (loop ? 9'999 + 7'999 : 20'000) + LATENCY - 12'000;
            EXPECT_EQ(peak(std::span{out.right}.first(start + 1)), 0.0F) << loop;
            EXPECT_EQ(out.right[start + 1], sampleOf(next, 1)) << loop;
            EXPECT_EQ(out.right[start + 999], sampleOf(next, 999)) << loop;
            EXPECT_EQ(out.left.back(), 0.0F) << loop;
        }
    }
}

TEST(Mixer, MusicThatDidNotStartYetIsReplacedWithoutASound) {
    const auto sound = steady(100'000);
    Mixer mixer;
    const auto first = mixer.start({.sound = &sound, .gain = {1.0F, 0.0F}});
    mixer.update();
    render(mixer, 1'000);
    const TakeOver at_bar{.from = first, .sync = MusicSync::BAR, .bar_ms = 5'000.0 / 48.0};
    const auto second = mixer.start({.sound = &sound, .gain = {0.0F, 0.5F}, .take_over = at_bar});
    mixer.update();
    render(mixer, 1'000);
    mixer.start({.sound = &sound, .gain = {0.0F, 1.0F}, .take_over = {.from = second, .sync = MusicSync::BAR, .bar_ms = 5'000.0 / 48.0}});
    mixer.update();
    const auto out = render(mixer, 5'000);
    mixer.update();
    EXPECT_FALSE(mixer.isPlaying(second));
    EXPECT_FALSE(mixer.isPlaying(first));
    EXPECT_EQ(out.right[3'000 + LATENCY - 1], 0.0F);
    EXPECT_EQ(out.right[3'000 + LATENCY], 0.5F) << "the third one starts where the second one would have";
}

TEST(Mixer, TheBarIsTheOneOfTheMusicThatIsHeard) {
    const auto sound = steady(100'000);
    Mixer mixer;
    const auto first = mixer.start({.sound = &sound, .gain = {1.0F, 0.0F}});
    mixer.update();
    render(mixer, 1'000);
    const auto second = mixer.start({.sound = &sound, .take_over = {.from = first, .sync = MusicSync::BAR, .bar_ms = 5'000.0 / 48.0}});
    mixer.update();
    render(mixer, 1'000);
    // Whoever starts it only knows the second one.
    mixer.start({.sound = &sound, .gain = {0.0F, 1.0F}, .take_over = {.from = second, .sync = MusicSync::BAR, .bar_ms = 7'000.0 / 48.0}});
    mixer.update();
    const auto out = render(mixer, 5'000);
    EXPECT_EQ(out.right[3'000 + LATENCY - 1], 0.0F);
    EXPECT_EQ(out.right[3'000 + LATENCY], 0.5F);
}

TEST(Mixer, MusicThatIsStoppedBeforeItStartsTakesTheOldOneWithIt) {
    const auto sound = steady(100'000);
    Mixer mixer;
    const auto old = mixer.start({.sound = &sound});
    mixer.update();
    render(mixer, 1'000);
    const auto next = mixer.start({.sound = &sound, .take_over = {.from = old, .sync = MusicSync::LOOP}});
    mixer.update();
    render(mixer, 1'000);
    mixer.stop(next, 20.0F);
    mixer.update();
    EXPECT_EQ(render(mixer, 2'000).left.back(), 0.0F);
}

TEST(Mixer, MusicDoesNotWaitForOneThatStandsStill) {
    const auto sound = steady(100'000);
    Mixer mixer;
    const auto old = mixer.start({.sound = &sound, .bus = 1, .gain = {1.0F, 0.0F}});
    mixer.update();
    render(mixer, 1'000);
    mixer.setBus(1, {.paused = true}, 0.0F);
    mixer.start({.sound = &sound, .bus = 2, .gain = {0.0F, 1.0F}, .take_over = {.from = old, .sync = MusicSync::LOOP}});
    mixer.update();
    EXPECT_EQ(render(mixer, 1'000).right.back(), 0.5F);
    mixer.update();
    EXPECT_FALSE(mixer.isPlaying(old));
}

TEST(Mixer, APausedBusGoesOnWithTheNextSample) {
    const auto sound = makeSound({.frames = 100'000}, numbered);
    Mixer mixer;
    mixer.setParents(std::array<BusId, 3>{0, 0, 1});
    const auto id = mixer.start({.sound = &sound, .bus = 2});
    mixer.update();
    render(mixer, 10 * BLOCKS);
    mixer.setBus(1, {.paused = true}, 0.0F);
    mixer.update();
    const auto before = render(mixer, 100 * BLOCKS);
    EXPECT_LT(biggestStep(before.left), GENTLE);
    EXPECT_EQ(before.left.back(), 0.0F);
    const u64 next = mixer.position(id);

    mixer.setBus(1, {}, 0.0F);
    mixer.update();
    const auto after = render(mixer, 20 * BLOCKS);
    EXPECT_LT(biggestStep(after.left), GENTLE);
    EXPECT_EQ(after.left[1'000], sampleOf(sound, next + 1'000 - LATENCY)) << "not one is left out";
}

TEST(Mixer, ASoundOnAPausedBusWaits) {
    const auto sound = steady(10'000);
    Mixer mixer;
    mixer.setBus(1, {.paused = true}, 0.0F);
    const auto waiting = mixer.start({.sound = &sound, .bus = 1});
    const auto stopped = mixer.start({.sound = &sound, .bus = 1});
    mixer.update();
    EXPECT_EQ(peak(render(mixer, 20'000).left), 0.0F);
    mixer.stop(stopped, 1'000.0F);
    mixer.update();
    render(mixer, 1'000);
    mixer.update();
    EXPECT_TRUE(mixer.isPlaying(waiting));
    EXPECT_FALSE(mixer.isPlaying(stopped)) << "nobody hears it, so it does not need time to fade out";
}

TEST(Mixer, WhatIsStoppedDuringAPauseDoesNotComeBack) {
    const auto sound = steady(100'000);
    Mixer mixer;
    const auto id = mixer.start({.sound = &sound, .bus = 1});
    mixer.update();
    render(mixer, 1'000);
    mixer.setBus(1, {.paused = true}, 0.0F);
    mixer.update();
    render(mixer, 1'000);
    mixer.stop(id, 1'000.0F);
    mixer.setBus(1, {}, 0.0F);
    mixer.update();
    EXPECT_EQ(peak(render(mixer, 1'000).left), 0.0F);
}

TEST(Mixer, TheGainOfEveryBusOnTheWayCounts) {
    const auto sound = steady(100'000);
    Mixer mixer;
    mixer.setParents(std::array<BusId, 4>{0, 2, 0, 2});  // The first one has its parent behind it.
    mixer.start({.sound = &sound, .bus = 1});
    mixer.update();
    EXPECT_EQ(render(mixer, 1'000).left[LATENCY], 0.5F) << "no bus makes it come later";
    mixer.setBus(MASTER, {.gain = 0.5F}, 0.0F);
    mixer.setBus(1, {.gain = 0.5F}, 0.0F);
    mixer.setBus(2, {.gain = 0.5F}, 0.0F);
    mixer.setBus(3, {.gain = 0.0F}, 0.0F);
    mixer.update();
    const auto out = render(mixer, 1'000);
    EXPECT_EQ(out.left.back(), 0.0625F);
    EXPECT_LT(biggestStep(out.left), GENTLE);
}

TEST(Mixer, LowPassTakesOnlyTheHighNotes) {
    const auto low = tone(100.0, 48'000, 100'000);
    const auto high = tone(8'000.0, 48'000, 100'000);
    Mixer mixer;
    mixer.start({.sound = &low, .bus = 1, .gain = {1.0F, 0.0F}, .loop = true});
    mixer.start({.sound = &high, .bus = 1, .gain = {0.0F, 1.0F}, .loop = true});
    mixer.setBus(1, {.lowpass_hz = 1'000.0F}, 0.0F);
    mixer.update();
    render(mixer, 1'000);
    const auto on = render(mixer, 10'000);
    EXPECT_NEAR(measureTone(on.left, 100.0).volume, 0.5, 0.005);
    EXPECT_NEAR(measureTone(on.right, 8'000.0).volume, 0.5 / 73.0, 0.001) << "12 dB for each of the three octaves, and a bit more";

    mixer.setBus(1, {}, 200.0F);
    mixer.update();
    const auto change = render(mixer, 12'000);
    EXPECT_LT(biggestStep(change.left), 0.5F * 2.0F * std::numbers::pi_v<f32> * 100.0F / 48'000.0F * 1.02F);
    EXPECT_EQ(render(mixer, 1).right.front(), sampleOf(high, 23'000 - LATENCY)) << "it does nothing at all when it is off";
}

TEST(Mixer, ADuckReachesItsDepthInTimeAndLetsGo) {
    const auto music = steady(200'000);
    const auto hit = steady(as<u64>(100 * MS), 0.0F);
    const auto roar = steady(100'000, 0.0F);
    Mixer mixer;
    mixer.start({.sound = &music, .bus = 1});
    mixer.update();
    render(mixer, 1'000);
    const auto id = mixer.start({.sound = &roar, .bus = 2, .duck = {.bus = 1, .gain = 0.5F, .attack_ms = 20.0F, .release_ms = 200.0F}});
    mixer.start({.sound = &hit, .bus = 2, .duck = {.bus = 1, .gain = 0.8F, .attack_ms = 10.0F}});
    mixer.update();
    const auto down = render(mixer, as<usize>(100 * MS));
    EXPECT_GT(down.left[as<usize>(15 * MS)], 0.3F);
    EXPECT_NEAR(down.left[as<usize>(23 * MS)], 0.25F, 0.001F);
    EXPECT_LT(biggestStep(down.left), 0.25F / (20.0F * MS) * 1.05F);
    mixer.stop(id, 1'000.0F);
    mixer.update();
    const auto up = render(mixer, as<usize>(220 * MS));
    EXPECT_NEAR(up.left[as<usize>(100 * MS)], 0.375F, 0.01F);
    EXPECT_EQ(up.left.back(), 0.5F);
    EXPECT_LT(biggestStep(up.left), 0.25F / (200.0F * MS) * 1.05F);
}

TEST(Mixer, ManyLoudVoicesStayBelowTheCeiling) {
    std::vector<Sound> sounds;
    sounds.reserve(64);
    for (int i = 0; i < 64; ++i) {
        sounds.push_back(tone(50.0 + (37.0 * i), 48'000, 5'000, 0.9));
    }
    Mixer mixer;
    mixer.setCeiling(0.8F);
    mixer.setBus(MASTER, {.gain = 2.0F}, 0.0F);
    for (const auto& sound : sounds) {
        mixer.start({.sound = &sound});
    }
    mixer.update();
    const auto all = render(mixer, 60 * BLOCKS);
    EXPECT_LE(peak(all.left), 0.8F * 1.000001F);
    EXPECT_GT(peak(all.left), 0.7F);

    // Later a quiet one is not changed any more.
    render(mixer, 1'500 * BLOCKS);
    mixer.start({.sound = &sounds[0], .gain = vec2f{0.1F}});
    mixer.update();
    const auto alone = render(mixer, 1'000);
    for (usize i = 0; i < 900; ++i) {
        ASSERT_EQ(alone.left[LATENCY + i], sampleOf(sounds[0], i) * 0.1F) << i;
    }
}

TEST(Mixer, OldIdsDoNothing) {
    const auto sound = steady(100);
    const auto longer = steady(10'000);
    Mixer mixer;
    const auto old = mixer.start({.sound = &sound});
    mixer.update();
    render(mixer, 1'000);
    mixer.update();
    const auto now = mixer.start({.sound = &longer});
    ASSERT_EQ(old.slot, now.slot) << "the place is used again";
    mixer.stop(old);
    mixer.setGain(old, vec2f{0.0F});
    mixer.stop({});
    mixer.update();
    EXPECT_EQ(render(mixer, 1'000).left.back(), 0.5F);
    EXPECT_EQ(mixer.position(old), 0U);
}

TEST(Mixer, StartsNoMoreThanItHasPlacesFor) {
    const auto sound = steady(100, 0.001F);
    MemoryFiles files;
    files.add("music", steady(10'000));
    Streams streams{files.open()};
    Mixer mixer;
    u32 count = 0;
    while (mixer.isPlaying(mixer.start({.sound = &sound}))) {
        ASSERT_LT(++count, MAX_VOICES);
    }
    EXPECT_GT(count, 500U);
    EXPECT_TRUE(mixer.isPlaying(mixer.start({.stream = streams.open({.files = {"music"}})}))) << "there is always a place for music";
    mixer.update();
    render(mixer, 1'000);
    mixer.update();
    EXPECT_TRUE(mixer.isPlaying(mixer.start({.sound = &sound})));
}

TEST(Mixer, ARetiredSoundStaysUntilItsLastVoiceHasEnded) {
    auto sound = std::make_unique<Sound>(steady(100'000));
    Mixer mixer;
    const auto id = mixer.start({.sound = sound.get()});
    mixer.update();
    mixer.retire(std::move(sound));
    mixer.update();
    EXPECT_EQ(render(mixer, 1'000).left.back(), 0.5F);
    mixer.update();
    EXPECT_EQ(mixer.retired_.size(), 1U);
    mixer.stop(id);
    mixer.update();
    render(mixer, 1'000);
    mixer.update();
    EXPECT_TRUE(mixer.retired_.empty());
}

TEST(Mixer, MetersShowEveryBus) {
    const auto sound = tone(1'000.0, 48'000, 48'000, 0.5);
    Mixer mixer;
    mixer.start({.sound = &sound, .bus = 1, .loop = true});
    mixer.setBus(MASTER, {.gain = 0.5F}, 0.0F);
    mixer.update();
    render(mixer, 10'000);
    EXPECT_NEAR(mixer.meter(1).peak, 0.5F, 0.002F);
    EXPECT_NEAR(mixer.meter(1).rms, 0.3536F, 0.002F);
    EXPECT_NEAR(mixer.meter(MASTER).peak, 0.25F, 0.002F);
    EXPECT_EQ(mixer.meter(2).peak, 0.0F);
}

TEST(Mixer, NumbersThatAreNoNumbersMakeNoNoise) {
    const f32 nan = std::numeric_limits<f32>::quiet_NaN();
    const f32 inf = std::numeric_limits<f32>::infinity();
    const auto sound = steady(100'000);
    Mixer mixer;
    const auto id = mixer.start({.sound = &sound, .bus = 1, .gain = {nan, -1.0F}, .pitch = nan, .fade_ms = nan});
    mixer.start(
        {.sound = &sound, .bus = 1, .gain = {inf, inf}, .pitch = inf, .fade_ms = -1.0F, .stems = {inf}, .duck = {.bus = 1, .gain = nan, .attack_ms = nan}});
    mixer.setGain(id, {nan, inf}, nan);
    mixer.setPitch(id, inf, inf);
    mixer.setStems(id, std::array{nan, inf}, -inf);
    mixer.setBus(1, {.gain = nan, .lowpass_hz = nan}, nan);
    mixer.setCeiling(nan);
    mixer.update();
    render(mixer, 1'000);
    mixer.setBus(1, {.gain = inf, .lowpass_hz = inf}, -inf);
    mixer.setCeiling(0.9F);
    mixer.update();
    const auto out = render(mixer, 5'000);
    EXPECT_TRUE(std::ranges::all_of(out.left, [](f32 sample) { return std::isfinite(sample); }));
    EXPECT_LE(peak(out.left), 0.9F * 1.000001F);
}

// All threads of the engine at once, and a game that does anything at any time. It is here for the sanitizers too.
TEST(Mixer, SurvivesWhateverAGameDoes) {
    const Quiet quiet;
    std::minstd_rand random{1};  // NOLINT(bugprone-random-generator-seed) A mistake has to come again.
    MemoryFiles files;
    files.add("one", makeSound({.rate = 44'100, .frames = 20'000}, numbered), SoundCodec::QOA);
    files.add("two", makeSound({.rate = 44'100, .frames = 20'000}, numbered));
    files.add("long", makeSound({.channels = 4, .frames = 300'000, .loop_start = 1'000, .stems = {"a", "b"}}, numbered));
    const std::array<std::vector<std::string>, 4> tracks{{{"one"}, {"one", "two"}, {"long"}, {"missing"}}};
    const auto new_sound = [](u32 size) {
        return std::make_unique<Sound>(makeSound({.channels = 1 + (size % 2), .frames = 1 + size, .loop_start = size / 2}, numbered));
    };
    std::array<std::unique_ptr<Sound>, 10> sounds;
    std::ranges::generate(sounds, [&] { return new_sound(random() % 3'000); });

    Streams streams{files.open()};
    Mixer mixer;
    std::atomic<bool> done = false;
    std::jthread disk{[&] {
        while (!done) {
            if (!streams.fill()) {
                std::this_thread::yield();
            }
        }
    }};
    bool sane = true;
    u32 allocations = 0;
    std::jthread card{[&] {
        std::array<f32, 512> part{};
        const u32 before = threadAllocations();
        while (!done) {
            mixer.render(part);
            sane = sane && std::ranges::all_of(part, [](f32 sample) { return std::abs(sample) < 1.0001F; });
        }
        allocations = threadAllocations() - before;
    }};

    std::uniform_real_distribution<f32> uniform{0.0F, 1.0F};
    std::vector<VoiceId> voices(100);
    const auto any_voice = [&]() -> VoiceId& { return voices[random() % voices.size()]; };
    const auto any_bus = [&] { return as<BusId>(random() % MAX_BUSES); };
    for (int i = 0; i < 10'000; ++i) {
        const f32 x = uniform(random);
        const f32 ms = x * 50.0F;
        switch (random() % 11) {
            case 0:
            case 1:
            case 2: {
                VoiceCI ci{.bus = any_bus(), .gain = {x, 1.0F - x}, .pitch = 4.0F * x, .fade_ms = ms};
                if (random() % 3 == 0) {
                    ci.stream = streams.open({.files = tracks[random() % tracks.size()], .loop = random() % 2 == 0, .start = random() % 30'000});
                } else {
                    ci.sound = sounds[random() % sounds.size()].get();
                    ci.loop = random() % 2 == 0;
                    ci.start = random() % 2'000;
                }
                ci.duck = {.bus = any_bus(), .gain = x, .attack_ms = ms, .release_ms = ms};
                ci.take_over = {.from = any_voice(), .sync = as<MusicSync>(random() % 3), .bar_ms = x * 200.0, .fade_ms = ms};
                any_voice() = mixer.start(std::move(ci));
                break;
            }
            case 3:
                mixer.stop(any_voice(), ms);
                break;
            case 4:
                mixer.setGain(any_voice(), {x, x * 2.0F}, ms);
                break;
            case 5:
                mixer.setPitch(any_voice(), x * 10.0F, ms);
                break;
            case 6:
                mixer.setStems(any_voice(), std::array{x, 1.0F - x}, ms);
                break;
            case 7:
                mixer.setBus(any_bus(), {.gain = 2.0F * x, .lowpass_hz = x * 30'000.0F, .paused = random() % 4 == 0}, ms);
                break;
            case 8: {
                std::array<BusId, MAX_BUSES> parents{};
                for (u32 bus = 1; bus < MAX_BUSES; ++bus) {
                    parents[bus] = as<BusId>(random() % bus);
                }
                mixer.setParents(parents);
                break;
            }
            case 9:
                if (random() % 10 == 0) {
                    mixer.retire(std::exchange(sounds[random() % sounds.size()], new_sound(random() % 3'000)));
                }
                break;
            default:
                files.broken = random() % 4 == 0;
        }
        (void)mixer.position(any_voice());
        (void)mixer.meter(any_bus());
        if (random() % 10 == 0) {
            mixer.update();
        }
        if (random() % 100 == 0) {
            std::this_thread::yield();
        }
    }

    // Every voice ends, and everything that it used goes.
    for (u32 slot = 0; slot < MAX_VOICES; ++slot) {
        mixer.stop({.slot = slot, .generation = mixer.generations_[slot]});
    }
    for (const auto start = std::chrono::steady_clock::now(); std::chrono::steady_clock::now() - start < 20s; std::this_thread::yield()) {
        mixer.update();
        if (mixer.free_slots_.size() == MAX_VOICES) {
            break;
        }
    }
    done = true;
    card.join();
    disk.join();
    EXPECT_EQ(mixer.free_slots_.size(), MAX_VOICES);
    EXPECT_TRUE(sane);
    EXPECT_EQ(allocations, 0U) << "in the thread of the sound card";
    EXPECT_TRUE(mixer.retired_.empty());
    streams.fill();
    EXPECT_TRUE(streams.streams_.empty());
}
