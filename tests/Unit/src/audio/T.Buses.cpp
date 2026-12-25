#include <algorithm>
#include <cmath>
#include <functional>
#include <iterator>

#include "GameAudio.h"
#include "mle/utils/File.h"

using namespace mle::audio;

namespace {
/// A steady sound on every bus. The one on "combat" has a gain of 1/2, the one on "ui" 1/8.
class AudioBuses : public GameAudio {
  protected:
    static constexpr std::string_view TABLE = R"(
        combat = { parent = "sfx", gain_db = -6.0206, volume = true },
        snapshots = {
            paused = { sfx = { pause = true } },
            quiet = { sfx = { gain_db = -6.0206 }, ui = { gain_db = -80 } },
            far = { combat = { gain_db = -6.0206 } },
            under_water = { master = { lowpass_hz = 200 } },
        },
    )";
    VoiceHnd combat_;
    VoiceHnd ui_;

    void beginWith(std::string_view buses) {
        writeSound("steady.wav", longSteady());
        writeSound("high.wav", tone(4'000.0, 48'000, 48'000));
        writeTable("buses", buses);
        writeTable("events", R"(
            combat = { variants = { "steady.wav" }, bus = "combat" },
            ui = { variants = { "steady.wav" }, bus = "ui", volume = 0.125 },
            high = { variants = { "high.wav" } },
        )");
        begin();
        combat_ = Audio::i().start("combat");
        ui_ = Audio::i().start("ui");
    }
    static void set(const std::string& name, f32 value) { ASSERT_EQ(Console::i().run(fmt::format("{} {}", name, value)), Result::OK); }
};
}  // namespace

TEST_F(AudioBuses, HaveVolumesForThePlayerOnACurveThatSoundsEven) {
    beginWith(TABLE);
    EXPECT_NEAR(level().x, 0.25F + 0.0625F, 0.0001F);
    set("audio.volume.combat", 0.5F);
    EXPECT_NEAR(level().x, (0.25F * std::pow(10.0F, -10.0F / 20.0F)) + 0.0625F, 0.0001F) << "10 dB less sound half as loud";
    set("audio.volume.combat", 1.0F);
    set("audio.volume.master", 0.5F);
    EXPECT_NEAR(level().x, 0.3125F * std::pow(10.0F, -10.0F / 20.0F), 0.0001F);
    EXPECT_NE(Console::i().run("audio.volume.master 1.1"), Result::OK);
}

TEST_F(AudioBuses, HalfOfTheVolumeIsHalfAsLoudInALoudMomentToo) {
    beginWith(TABLE);
    std::vector<VoiceHnd> fight;
    std::ranges::generate_n(std::back_inserter(fight), 8, [] { return Audio::i().start("combat"); });
    const f32 full = level(60).x;
    EXPECT_NEAR(full, 0.891F, 0.001F) << "the limiter has a lot to do";
    set("audio.volume.master", 0.5F);
    EXPECT_NEAR(level(60).x, full * std::pow(10.0F, -10.0F / 20.0F), 0.001F);
}

TEST_F(AudioBuses, ThePlayerDecidesNothingButTheLoudness) {
    beginWith(TABLE);
    set("audio.volume.sfx", 0.02F);
    run(1);
    EXPECT_EQ(gains("combat").size(), 1U) << "very quiet is not too quiet when the player wants it";
    set("audio.volume.sfx", 0.0F);
    EXPECT_NEAR(level().x, 0.0625F, 0.0001F);
    EXPECT_EQ(gains("combat").size(), 0U) << "but what is switched off needs no voice";
}

TEST_F(AudioBuses, RememberTheVolumesOfThePlayer) {
    std::ofstream{dir_ / "settings.cfg"} << "audio.volume.combat = 0\naudio.volume.ui = 0\n";
    Console::i().loadSettings(dir_ / "settings.cfg");
    beginWith(TABLE);
    EXPECT_EQ(peak(run(20).left), 0.0F) << "from the first sample on";
    EXPECT_NE(Console::i().run("audio.volume.other 1"), Result::OK);
    writeTable("buses", R"(combat = { parent = "sfx" }, other = { volume = true })");
    reload({"audio/buses.lua"});
    EXPECT_NEAR(level().x, 0.5F, 0.0001F) << "the player has no say in this one any more";
    set("audio.volume.other", 0.3F);
    set("audio.volume.ui", 0.7F);
    ASSERT_EQ(Console::i().saveSettings(), Result::OK);
    EXPECT_NE(readFileString(dir_ / "settings.cfg")->find("audio.volume.other = 0.3\n"), std::string::npos);
}

TEST_F(AudioBuses, NeverJump) {
    beginWith(TABLE);
    run(20);
    for (const auto& change : std::vector<std::function<void()>>{
             [&] { set("audio.volume.master", 0.0F); },
             [&] { set("audio.volume.master", 1.0F); },
             [] { Audio::i().setSnapshot("quiet", true); },
             [] { Audio::i().setSnapshot("quiet", false); },
         }) {
        change();
        EXPECT_LT(biggestStep(run(20).left), 0.0001F);
    }
}

TEST_F(AudioBuses, SnapshotsAddUp) {
    beginWith(TABLE);
    Audio::i().setSnapshot("quiet", true);
    EXPECT_NEAR(level().x, 0.125F, 0.0001F);
    Audio::i().setSnapshot("far", true);
    EXPECT_NEAR(level().x, 0.0625F, 0.0001F);
    Audio::i().setSnapshot("paused", true);
    EXPECT_NEAR(level().x, 0.0F, 0.0001F);
    Audio::i().setSnapshot("paused", false);
    Audio::i().setSnapshot("quiet", false);
    EXPECT_NEAR(level().x, 0.125F + 0.0625F, 0.0001F);

    combat_.reset();
    ui_.reset();
    run(20);
    const auto high = Audio::i().start("high");
    EXPECT_NEAR(peak(run(20).left), 0.5F, 0.01F);
    Audio::i().setSnapshot("under_water", true);
    run(20);
    EXPECT_LT(peak(run(5).left), 0.01F);

    Audio::i().setSnapshot("pausd", true);
    EXPECT_EQ(takeError(), R"(there is no snapshot "pausd", did you mean "paused"?)");
}

TEST_F(AudioBuses, AreSilentInTheBackgroundWhenThePlayerWantsThat) {
    beginWith(TABLE);
    Audio::i().setInBackground(true);
    EXPECT_NEAR(level().x, 0.3125F, 0.0001F);
    ASSERT_EQ(Console::i().run("audio.mute_in_background 1"), Result::OK);
    EXPECT_EQ(level().x, 0.0F);
    Audio::i().setInBackground(false);
    EXPECT_NEAR(level().x, 0.3125F, 0.0001F);
}

TEST_F(AudioBuses, CanBeReadAgainWhileTheyPlay) {
    beginWith(TABLE);
    Audio::i().setSnapshot("quiet", true);
    run(20);
    writeTable("buses", R"(more = {}, fight = {}, combat = { parent = "fight" }, snapshots = { quiet = { fight = { gain_db = -6.0206 } } })");
    reload({"audio/buses.lua"});
    EXPECT_NEAR(level().x, 0.25F + 0.0625F, 0.0001F) << "the snapshot is still on, but it is another one";
    set("audio.volume.sfx", 0.0F);
    EXPECT_NEAR(level().x, 0.25F + 0.0625F, 0.0001F) << "combat has another parent now";

    writeTable("events", R"(combat = { variants = { "steady.wav" } })");
    writeTable("buses", "");
    reload({"audio/buses.lua", "audio/events.lua"});
    EXPECT_EQ(level().x, 0.0F) << "on sfx, because there is no combat any more";
    set("audio.volume.sfx", 1.0F);
    EXPECT_NEAR(level().x, 0.5F, 0.0001F);

    writeTable("buses", "master = { limiter_db = -20 }");
    reload({"audio/buses.lua"});
    EXPECT_NEAR(level().x, 0.1F, 0.0001F);
}

TEST_F(AudioBuses, ShowWhatIsOnThem) {
    beginWith(TABLE);
    run(20);
    std::map<std::string, BusInfo, std::less<>> buses;
    for (const auto& bus : Audio::i().buses()) {
        buses.emplace(bus.name, bus);
    }
    EXPECT_EQ(buses.size(), 5U);
    EXPECT_EQ(buses.at("combat").parent, "sfx");
    EXPECT_NEAR(buses.at("combat").meter.peak, 0.25F, 0.0001F);
    EXPECT_NEAR(buses.at("ui").meter.rms, 0.0625F, 0.0001F);
    EXPECT_NEAR(buses.at("master").meter.peak, 0.3125F, 0.0001F);
}
