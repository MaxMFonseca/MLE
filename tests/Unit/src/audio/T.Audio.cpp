#include <chrono>
#include <functional>
#include <memory>
#include <thread>

#include "GameAudio.h"
#include "mle/core/Allocations.h"
#include "mle/utils/RNG.h"

using namespace mle::audio;
using namespace std::chrono_literals;

namespace {
class AudioTest : public GameAudio {
  protected:
    /// Updates until this is true, but not forever.
    static bool waitFor(const std::function<bool()>& condition) {
        const auto start = std::chrono::steady_clock::now();
        while (!condition()) {
            if (std::chrono::steady_clock::now() - start > 20s) {
                return false;
            }
            std::this_thread::yield();
            Audio::i().update(DT);
        }
        return true;
    }
};
}  // namespace

TEST_F(AudioTest, PlaysWithAndWithoutASoundCard) {
    audio_.reset();
    audio_.emplace();
    writeSound("base.wav", steady(20'000, 0.1F));
    writeTable("music", R"(forest = { stems = { base = "base.wav" } })");
    begin();
    Audio::i().music().play("forest");
    EXPECT_TRUE(waitFor([] { return Audio::i().buses().front().meter.peak > 0.05F; }));
}

TEST_F(AudioTest, DoesNotEndInTheMiddleOfAWave) {
    audio_.reset();
    audio_.emplace();
    writeSound("base.wav", steady(20'000, 0.1F));
    writeTable("music", R"(forest = { stems = { base = "base.wav" } })");
    begin();
    Audio::i().music().play("forest");
    ASSERT_TRUE(waitFor([] { return Audio::i().buses().front().meter.peak > 0.05F; }));
    Audio::i().shutdown();
    EXPECT_EQ(Audio::i().mixer_.ready_[0].back(), 0.0F);
}

TEST_F(AudioTest, ReadsNoFileAfterItsEnd) {
    writeSound("hit.wav", steady(1'000));
    writeTable("events", R"(hit = { variants = { "hit.wav" } })");
    std::destroy_at(&jobs_);
    std::construct_at(&jobs_, Jobs::CI{.workers = 0, .shuffle = 1});  // A job only runs when somebody waits for it.
    begin();
    const auto job = Audio::i().sounds_.loads_.at("hit.wav").job;
    Audio::i().reload({{"hit.wav"}});
    EXPECT_FALSE(job.done());
    audio_.reset();
    EXPECT_TRUE(job.done()) << "Files is the next one that goes";
}

#ifdef MLE_IS_DEBUG_BUILD
using AudioDeathTest = AudioTest;

TEST_F(AudioDeathTest, IsOnlyForTheMainThread) {
    const auto elsewhere = [](const auto& f) { std::thread{f}.join(); };
    EXPECT_DEATH(elsewhere([] { Audio::i().play("hit"); }), "called by thread");
    EXPECT_DEATH(elsewhere([] { Audio::i().stopOneShots(); }), "called by thread");
    EXPECT_DEATH(elsewhere([] { Audio::i().music().stop(); }), "called by thread");
    EXPECT_DEATH(elsewhere([] { Audio::i().setSnapshot("paused", true); }), "called by thread");
    EXPECT_DEATH(elsewhere([] { Audio::i().setListener({}); }), "called by thread");
}
#endif

/// The mixer, the streams and the jobs that load sounds have threads of their own, like in a game, but no sound card slows them down.
TEST_F(AudioTest, SurvivesTenThousandRandomCalls) {
    const Quiet quiet;
    writeSound("steady.wav", steady(20'000));
    writeSound("short.wav", steady(10));
    writeSound("stereo.wav", makeSound({.rate = 22'050, .channels = 2, .frames = 9'000, .loop_start = 1'000, .loop_end = 8'000}, numbered));
    writeSound("base.wav", steady(20'000, 0.1F));
    writeSound("combat.wav", steady(20'000, 0.2F));
    std::ofstream{dir_ / "game" / "bad.wav"} << "this is no sound";
    // Two versions of each table, for reading them again
    constexpr std::array<std::string_view, 2> BUSES{
        R"(combat = { parent = "sfx", voices = 6, volume = true }, snapshots = { a = { sfx = { pause = true } }, b = { master = { lowpass_hz = 500 } } })",
        R"(combat = { parent = "magic" }, magic = { parent = "sfx" }, sfx = { voices = 20 }, snapshots = { a = { combat = { gain_db = -10 } } })",
    };
    constexpr std::array<std::string_view, 2> EVENTS{
        R"(one = { variants = { "steady.wav", "short.wav", "bad.wav" }, bus = "combat", limit = { instances = 4, cooldown_ms = 10 }, coalesce = {},
                   spatial = { near = 5, far = 40 }, duck = { bus = "music" } },
           two = { variants = { "stereo.wav" }, pitch = { 0.1, 4 }, volume = { 0, 2 }, pick = "random" },
           three = { variants = { "gone.wav" } })",
        R"(one = { variants = { "stereo.wav" }, limit = { instances = 2, steal = "oldest" }, duck = { bus = "magic", gain_db = -80, attack_ms = 0 } },
           three = { variants = { "steady.wav" }, bus = "ui", limit = { instances = 1, steal = "none" } })",
    };
    constexpr std::array<std::string_view, 2> MUSIC{
        R"(forest = { stems = { base = "base.wav", combat = "combat.wav" }, bpm = 400, states = { fight = { base = 1, combat = "danger" } } },
           cave = { stems = { base = "combat.wav" } })",
        R"(forest = { stems = { base = "combat.wav" }, bus = "ui", states = { walk = { base = "danger" } } }, broken = { stems = { base = "bad.wav" } })",
    };
    writeTable("buses", BUSES[0]);
    writeTable("events", EVENTS[0]);
    writeTable("music", MUSIC[0]);
    std::destroy_at(&jobs_);
    std::construct_at(&jobs_, Jobs::CI{.workers = 2});
    Audio::i().setLua(&lua_);

    auto& mixer = Audio::i().mixer_;
    auto& streams = Audio::i().streams_;
    std::atomic<u32> allocations = 0;
    std::atomic<f32> loudest = 0.0F;
    std::jthread player{[&](const std::stop_token& stop) {
        std::vector<f32> out(2UZ * 441);
        while (!stop.stop_requested()) {
            const u32 before = threadAllocations();
            mixer.render(out);
            allocations += threadAllocations() - before;
            loudest = std::max(loudest.load(), peak(out));
            std::this_thread::yield();
        }
    }};
    std::jthread reader{[&](const std::stop_token& stop) {
        while (!stop.stop_requested()) {
            if (!streams.fill()) {
                streams.wait(1ms);
            }
        }
    }};

    RNG rng{4711};
    const std::array<std::string, 4> events{"one", "two", "three", "four"};
    const std::array<std::string, 5> sounds{"steady.wav", "short.wav", "stereo.wav", "base.wav", "combat.wav"};
    std::array<VoiceHnd, 30> handles;
    const auto pos = [&] { return vec2f{rng.rngf(-50.0F, 50.0F), rng.rngf(-50.0F, 50.0F)}; };
    const auto ci = [&] { return PlayCI{.pos = rng.maybe() ? std::optional{pos()} : std::nullopt, .intensity = rng.rngf(0.0F, 2.0F), .key = rng.rngu(0, 3)}; };
    const auto read_again = [&](const std::string& name, std::string_view text) {
        // Not writeTable(), because that looks for changed files itself, and with workers it would have to wait for them.
        std::ofstream{dir_ / "game/audio" / (name + ".lua"), std::ios::binary} << fmt::format("return {{ {} }}", text);
        lua_.markStale("audio/" + name);
        Audio::i().reload({{"audio/" + name + ".lua"}});
    };
    for (int call = 0; call < 10'000; ++call) {
        auto& handle = handles[rng.rngu(0, handles.size() - 1)];
        auto& music = Audio::i().music();
        const f32 fade_ms = rng.rngf(0.0F, 100.0F);
        switch (rng.rngu(0, 24)) {
            case 0:
                handle = Audio::i().start(events[rng.rngu(0, 3)], ci());
                break;
            case 1:
                handle.reset();
                break;
            case 2:
                handle.setPos(pos());
                break;
            case 3:
                handle.setGain(rng.rngf(0.0F, 2.0F));
                break;
            case 4:
                handle.setPitch(rng.rngf(0.0F, 10.0F));
                break;
            case 5:
                Audio::i().setListener({.focus = pos(), .yaw = rng.rngf(-10.0F, 10.0F)});
                break;
            case 6:
                Audio::i().setSnapshot(rng.maybe() ? "a" : "b", rng.maybe());
                break;
            case 7:
                Audio::i().setInBackground(rng.maybe());
                break;
            case 8:
                std::ignore = Console::i().run(fmt::format("audio.volume.{} {}", rng.maybe() ? "sfx" : "master", rng.rngf()));
                break;
            case 9:
                std::ignore = Console::i().run(fmt::format("audio.voices {}", rng.rngu(8, 100)));
                break;
            case 10:
                music.play(rng.maybe() ? "forest" : "cave", {.crossfade_ms = fade_ms, .sync = as<MusicSync>(rng.rngu(0, 2))});
                break;
            case 11:
                music.play("broken");
                break;
            case 12:
                music.stop(fade_ms);
                break;
            case 13:
                music.setState(rng.maybe() ? "fight" : "walk", fade_ms);
                break;
            case 14:
                music.setParam("danger", rng.rngf());
                break;
            case 15:
                std::ignore = Audio::i().voices();
                if (rng.maybe(0.2F)) {
                    Audio::i().stopOneShots();
                }
                break;
            case 16:
                std::ignore = Audio::i().buses();
                break;
            case 17:
                Audio::i().reload({{sounds[rng.rngu(0, 4)]}});
                break;
            case 18:
                if (rng.maybe(0.2F)) {
                    read_again("buses", BUSES[rng.rngu(0, 1)]);
                    read_again("events", EVENTS[rng.rngu(0, 1)]);
                    read_again("music", MUSIC[rng.rngu(0, 1)]);
                }
                break;
            case 19:
            case 20:
                Audio::i().update(rng.rngf(0.0F, 0.1F));
                break;
            default:
                Audio::i().play(events[rng.rngu(0, 3)], ci());
        }
    }

    handles = {};
    Audio::i().music().stop();
    Audio::i().setSnapshot("a", false);  // Nothing ends while its bus is paused.
    EXPECT_TRUE(waitFor([&] { return Audio::i().voices().empty() && mixer.free_slots_.size() == MAX_VOICES; })) << "every voice comes back";
    EXPECT_TRUE(waitFor([&] { return mixer.retired_.empty(); })) << "and so does the memory of old sounds";
    EXPECT_EQ(allocations, 0U);
    EXPECT_GT(loudest, 0.1F);
    EXPECT_LE(loudest, 1.0F);
}
