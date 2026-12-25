#include <memory>
#include <tuple>

#include "TestUtils.h"
#include "mle/audio/Audio.h"
#include "mle/client/Client.h"
#include "mle/core/Console.h"
#include "mle/core/Files.h"
#include "mle/utils/File.h"
#include "mle/utils/Stopwatch.h"

namespace {
/// Plays an event from Lua again and again. Somebody writes it, and its sound, while the game runs.
class LiveLayer final : public client::Layer {
  public:
    explicit LiveLayer(bool& has_played) :
        has_played_(has_played) {}

    void update(const client::UpdateTiming& /*timing*/) override {
        if (++updates_ == 5) {
            const std::vector<i16> samples(480, 10'000);
            const auto sound = unwrap(SoundFile::encode({.frames = samples.size()}, SoundCodec::PCM16, samples));
            EXPECT_EQ(writeFileAtomic(testDir() / "game/test.wav", sound), Result::OK);
            EXPECT_EQ(writeFileAtomic(testDir() / "game/audio/events.lua", R"(return { test = { variants = { "test.wav" } } })"), Result::OK);
        }
        EXPECT_EQ(Console::i().run("lua C.audio.play('test')"), Result::OK);
        for (const auto& event : Audio::i().counts()) {
            has_played_ = has_played_ || event.counts[as<usize>(PlayResult::PLAYED)] > 0;
        }
        if (has_played_ || watch_.elapsedSec() > 20.0F) {
            EXPECT_EQ(Console::i().run("stop"), Result::OK);
        }
    }

  private:
    bool& has_played_;
    int updates_ = 0;
    Stopwatch watch_;
};
}  // namespace

TEST(LiveAudio, AGameHearsWhatWasWrittenWhileItRuns) {
    std::filesystem::create_directories(testDir() / "game/audio");
    bool has_played = false;
    Client::i().pushGameLayer(std::make_unique<LiveLayer>(has_played));
    Client::i().run();
    EXPECT_TRUE(has_played);

    std::filesystem::remove_all(testDir() / "game/audio");
    std::filesystem::remove(testDir() / "game/test.wav");
    std::ignore = Files::i().takeChanged();
    Client::i().lua().clearErrors();
}
