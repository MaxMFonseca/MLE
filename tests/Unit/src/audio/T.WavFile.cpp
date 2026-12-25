#include "World.h"
#include "mle/audio/Utils.h"

namespace {
/// 16 bits per sample, 48,000 per second. The file says that it has `size` bytes of them.
std::string wavFile(const std::vector<i16>& samples, u16 channels, u32 size) {
    std::string ret;
    const auto add = [&](const auto& number) { ret.append(rAs<const char*>(&number), sizeof(number)); };
    ret += "RIFF";
    add(as<u32>(36 + size));
    ret += "WAVEfmt ";
    add(u32{16});
    add(u16{1});
    add(channels);
    add(u32{48'000});
    add(as<u32>(96'000 * channels));
    add(as<u16>(2 * channels));
    add(u16{16});
    ret += "data";
    add(size);
    ret.append(rAs<const char*>(samples.data()), samples.size() * sizeof(i16));
    return ret;
}
}  // namespace

TEST(WavFile, IsReadFromTheTree) {
    World w;
    w.write("game/sounds/select.wav", wavFile({0, 16'384, -16'384, 0}, 2, 8));
    w.mod("bob", "sounds/shot.wav", wavFile({-32'768}, 1, 2));
    w.start();
    const auto select_r = loadWavFile("sounds/select.wav");
    ASSERT_TRUE(select_r.has_value());
    EXPECT_EQ(select_r->samples, (std::vector<f32>{0.0F, 0.5F, -0.5F, 0.0F}));
    EXPECT_EQ(select_r->channels, 2U);
    EXPECT_EQ(select_r->sample_rate, 48'000U);
    EXPECT_EQ(loadWavFile("sounds/shot.wav").value_or(WavData{}).samples, std::vector<f32>{-1.0F});
}

TEST(WavFile, MayBeBroken) {
    World w;
    w.write("game/none.wav", "this is no sound");
    w.write("game/empty.wav", wavFile({}, 1, 0));
    w.write("game/half.wav", wavFile({16'384, 16'384}, 1, 100));
    w.write("game/huge.wav", wavFile({16'384, 16'384}, 1, 0xFFFF'FF00U));
    w.start();
    const Log log;
    EXPECT_EQ(loadWavFile("none.wav").error_or(Result::OK), Result::CORRUPTED);
    EXPECT_EQ(loadWavFile("empty.wav").error_or(Result::OK), Result::CORRUPTED);
    EXPECT_EQ(loadWavFile("missing_sound.wav").error_or(Result::OK), Result::NOT_FOUND);
    EXPECT_EQ(log.text(), "This is no WAV file: none.wav\nFailed to read samples from WAV file: empty.wav\nthere is no file \"missing_sound.wav\"\n");
    EXPECT_EQ(loadWavFile("half.wav").value_or(WavData{}).samples, (std::vector<f32>{0.5F, 0.5F})) << "What is there can be heard";
    EXPECT_EQ(loadWavFile("huge.wav").value_or(WavData{}).samples, (std::vector<f32>{0.5F, 0.5F}));
}
