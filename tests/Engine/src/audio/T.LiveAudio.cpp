#include <filesystem>
#include <vector>

#include "EngineTest.h"
#include "World.h"
#include "mle/audio/Audio.h"
#include "mle/core/Console.h"
#include "mle/utils/File.h"
#include "mle/utils/Stopwatch.h"

namespace {
class LiveAudio : public EngineTest {};
}  // namespace

TEST_F(LiveAudio, AGameHearsWhatWasWrittenWhileItRuns) {
    const auto game = testDir() / "game";
    std::filesystem::create_directories(game / "audio");
    const std::vector<i16> samples(480, 10'000);
    ASSERT_EQ(writeFileAtomic(game / "test.wav", unwrap(SoundFile::encode({.frames = samples.size()}, SoundCodec::PCM16, samples))), Result::OK);
    ASSERT_EQ(writeFileAtomic(game / "audio/events.lua", R"(return { test = { variants = { "test.wav" } } })"), Result::OK);
    World::look();
    World::look();

    const auto has_played = [] {
        return std::ranges::any_of(Audio::i().counts(), [](const auto& event) { return event.counts[as<usize>(PlayResult::PLAYED)] > 0; });
    };
    const Stopwatch watch;
    while (!has_played() && watch.elapsedSec() < 20.0) {  // A job loads the sound.
        frames(1);
        EXPECT_EQ(Console::i().run("lua C.audio.play('test')"), Result::OK);
    }
    EXPECT_TRUE(has_played());

    std::filesystem::remove_all(game / "audio");
    std::filesystem::remove(game / "test.wav");
    std::ignore = World::takeChanged();
}
