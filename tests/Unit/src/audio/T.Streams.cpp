#include <thread>

#include "AudioTest.h"

using namespace mle::audio;

namespace {
constexpr f32 SCALE = 1.0F / 32'768.0F;

void fillAll(Streams& streams) {
    while (streams.fill()) {
    }
}

/// Renders music while its stream is always as full as it can be.
Output play(Mixer& mixer, Streams& streams, usize frames) {
    Output ret;
    while (ret.left.size() < frames) {
        fillAll(streams);
        const auto part = render(mixer, std::min(BLOCKS, frames - ret.left.size()));
        ret.left.insert(ret.left.end(), part.left.begin(), part.left.end());
        ret.right.insert(ret.right.end(), part.right.begin(), part.right.end());
    }
    return ret;
}
}  // namespace

TEST(Streams, SoundTheSameAsFromMemory) {
    const auto sound = makeSound({.channels = 4, .frames = 20'000, .loop_start = 3'007, .loop_end = 15'003, .stems = {"calm", "fight"}}, numbered);
    for (const auto codec : {SoundCodec::PCM16, SoundCodec::QOA}) {
        MemoryFiles files;
        files.add("a", sound, codec);
        const auto whole = unwrap(SoundFile::load("a", unwrap(files.open()("a"))));
        for (const auto& [loop, start] : {std::pair{true, 0U}, {true, 100'000U}, {false, 12'000U}, {false, 100'000U}}) {
            Streams streams{files.open()};
            Mixer from_disk;
            Mixer from_memory;
            const auto id = from_disk.start({.stream = streams.open({.files = {"a"}, .loop = loop, .start = start}), .gain = vec2f{0.5F}});
            from_memory.start({.sound = &whole, .gain = vec2f{0.5F}, .loop = loop, .start = start});
            from_disk.update();
            from_memory.update();
            const auto a = play(from_disk, streams, 40'000);  // Three rounds.
            const auto b = render(from_memory, 40'000);
            EXPECT_EQ(a.left, b.left) << loop << " from " << start;
            EXPECT_EQ(a.right, b.right) << loop << " from " << start;
            from_disk.update();
            EXPECT_EQ(from_disk.isPlaying(id), loop);
        }
    }
}

TEST(Streams, KeepWhatTheResamplerStillNeeds) {
    const auto sound = makeSound({.rate = 44'100, .frames = 20'480}, numbered);
    MemoryFiles files;
    files.add("a", sound);
    Streams streams{files.open()};
    Mixer from_disk;
    Mixer from_memory;
    from_disk.start({.stream = streams.open({.files = {"a"}, .loop = true}), .gain = vec2f{0.5F}});
    from_memory.start({.sound = &sound, .gain = vec2f{0.5F}, .loop = true});
    from_disk.update();
    from_memory.update();
    // A new part overwrites the oldest frames as soon as they are given back. After 209 blocks that is only one frame before the one that is heard.
    EXPECT_EQ(play(from_disk, streams, 40'000).left, render(from_memory, 40'000).left);
}

TEST(Streams, FilesOfOneTrackAreItsStems) {
    MemoryFiles files;
    const SoundInfo info{.channels = 2, .frames = 30'000, .loop_start = 5'000};
    files.add("calm", makeSound(info, numbered));
    files.add("fight", makeSound(info, [](u64 frame, u32 channel) { return as<i16>(-numbered(frame, channel)); }));
    Streams streams{files.open()};
    Mixer mixer;
    mixer.start({.stream = streams.open({.files = {"calm", "fight"}, .loop = true})});
    mixer.update();
    const auto both = play(mixer, streams, 1'500 * BLOCKS);
    EXPECT_EQ(peak(both.left), 0.0F) << "together they are silent, but only if they never drift apart";
    EXPECT_EQ(peak(both.right), 0.0F);

    const auto id = mixer.start({.stream = streams.open({.files = {"calm", "fight"}}), .stems = {1.0F, 0.0F}});
    mixer.update();
    const auto one = play(mixer, streams, 10'000);
    EXPECT_EQ(one.left[1'000], numbered(1'000 - LATENCY, 0) * SCALE);
    EXPECT_EQ(one.right[1'000], numbered(1'000 - LATENCY, 1) * SCALE);
    EXPECT_TRUE(mixer.isPlaying(id));
}

TEST(Streams, RefuseStemsThatDoNotFitTogether) {
    MemoryFiles files;
    const auto silence = [](u64, u32) { return i16{0}; };
    files.add("a", makeSound({.channels = 2, .frames = 1'000}, silence));
    files.add("shorter", makeSound({.channels = 2, .frames = 999}, silence));
    files.add("one channel", makeSound({.channels = 1, .frames = 1'000}, silence));
    files.add("other rate", makeSound({.rate = 44'100, .channels = 2, .frames = 1'000}, silence));
    files.add("other loop", makeSound({.channels = 2, .frames = 1'000, .loop_start = 10}, silence));
    files.add("stems", makeSound({.channels = 2, .frames = 1'000, .stems = {"left", "right"}}, silence));
    Streams streams{files.open()};
    for (const auto* other : {"shorter", "one channel", "other rate", "other loop", "stems", "missing"}) {
        const auto stream = streams.open({.files = {"a", other}});
        EXPECT_FALSE(stream->failed()) << "nobody has looked yet";
        streams.fill();
        EXPECT_TRUE(stream->failed()) << other;
        EXPECT_EQ(stream->info(), nullptr) << other;
    }
    const auto too_many = streams.open({.files = {"a", "a", "a", "a", "a"}});
    const auto too_short = streams.open({.files = {"a"}, .loop = true});
    streams.fill();
    EXPECT_TRUE(too_many->failed()) << "ten channels";
    EXPECT_TRUE(too_short->failed()) << "nobody can read that fast";
}

TEST(Streams, AVoiceWithoutItsFileEnds) {
    MemoryFiles files;
    Streams streams{files.open()};
    Mixer mixer;
    const auto sound = steady(100'000);
    const auto old = mixer.start({.sound = &sound});
    const auto id = mixer.start({.stream = streams.open({.files = {"missing"}}), .take_over = {.from = old}});
    mixer.update();
    render(mixer, 1'000);
    mixer.update();
    EXPECT_TRUE(mixer.isPlaying(id)) << "it waits for the disk";
    streams.fill();
    render(mixer, 1'000);
    mixer.update();
    EXPECT_FALSE(mixer.isPlaying(id));
    EXPECT_FALSE(mixer.isPlaying(old)) << "silence, and not music that nobody can stop any more";
}

TEST(Streams, MusicGoesOnAtTheRightPlaceAfterTheDiskWasSlow) {
    MemoryFiles files;
    // One side says which frame it is, the other one how loud it is.
    const auto sound = makeSound({.channels = 2, .frames = 100'000}, [](u64 frame, u32 channel) { return channel == 0 ? numbered(frame, 0) : i16{8'192}; });
    files.add("calm", sound);
    files.add("fight", sound);
    Streams streams{files.open()};
    Mixer mixer;
    const auto id = mixer.start({.stream = streams.open({.files = {"calm", "fight"}, .loop = true}), .gain = vec2f{0.5F}});
    mixer.update();
    fillAll(streams);
    // Nobody reads now. The buffer lasts for less than three seconds.
    const auto gap = render(mixer, 3'000 * BLOCKS);
    EXPECT_EQ(gap.right.back(), 0.0F);
    EXPECT_LT(biggestStep(std::span{gap.right}.subspan(1'000)), 0.001F);
    mixer.update();
    EXPECT_TRUE(mixer.isPlaying(id));
    const u64 next = mixer.position(id);

    streams.fill();
    EXPECT_EQ(peak(render(mixer, 10 * BLOCKS).right), 0.0F) << "with so little it would soon be silent again";
    fillAll(streams);
    const auto after = render(mixer, 40 * BLOCKS);
    EXPECT_LT(biggestStep(after.right), 0.001F);
    for (usize i = 1'000; i < 2'000; ++i) {
        ASSERT_EQ(after.left[i], sound.samples[2 * (next + i - LATENCY)] * SCALE) << i;
    }
}

TEST(Streams, AGapIsGentleAtTheHighestSpeedToo) {
    MemoryFiles files;
    files.add("a", steady(500'000));
    Streams streams{files.open()};
    Mixer mixer;
    mixer.start({.stream = streams.open({.files = {"a"}}), .pitch = 8.0F});
    mixer.update();
    fillAll(streams);
    const auto out = render(mixer, 20'000);
    EXPECT_NEAR(peak(out.left), 0.5F, 0.001F);
    EXPECT_EQ(out.left.back(), 0.0F);
    EXPECT_LT(biggestStep(std::span{out.left}.subspan(1'000)), 0.002F);
}

TEST(Streams, WhatCannotBeReadIsSilentButKeepsItsLength) {
    MemoryFiles files;
    const auto sound = makeSound({.frames = 400'000}, numbered);
    files.add("a", sound);
    Streams streams{files.open()};
    Mixer mixer;
    constexpr u64 START = 200'000;
    const auto id = mixer.start({.stream = streams.open({.files = {"a"}, .start = START})});
    mixer.update();
    streams.fill();
    streams.fill();
    files.broken = true;
    for (int i = 0; i < 10; ++i) {
        streams.fill();
    }
    files.broken = false;
    fillAll(streams);
    const auto out = render(mixer, 100'000);
    EXPECT_EQ(out.left[LATENCY + 1'000], sound.samples[START + 1'000] * SCALE);
    EXPECT_EQ(peak(std::span{out.left}.subspan(LATENCY + 20'000, 5'000)), 0.0F);
    for (usize i = 60'000; i < 61'000; ++i) {
        ASSERT_EQ(out.left[LATENCY + i], sound.samples[START + i] * SCALE) << i;
    }
    EXPECT_TRUE(mixer.isPlaying(id));
}

TEST(Streams, FilesAreClosedWhenTheVoiceHasEnded) {
    MemoryFiles files;
    files.add("a", steady(100'000));
    Streams streams{files.open()};
    Mixer mixer;
    const auto id = mixer.start({.stream = streams.open({.files = {"a"}})});
    mixer.update();
    fillAll(streams);
    EXPECT_EQ(streams.streams_.size(), 1U);
    mixer.stop(id);
    mixer.update();
    render(mixer, 1'000);
    mixer.update();
    streams.fill();
    EXPECT_TRUE(streams.streams_.empty());
}
