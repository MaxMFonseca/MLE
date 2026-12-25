#include "GameAudio.h"
#include "mle/audio/LuaAudio.h"

using namespace mle::audio;

namespace {
class LuaAudio : public GameAudio {
  protected:
    void SetUp() override {
        GameAudio::SetUp();
        writeSound("steady.wav", longSteady());
        writeSound("base.wav", steady(20'000, 0.1F));
        writeSound("combat.wav", steady(20'000, 0.2F));
        writeTable("buses", "snapshots = { paused = { sfx = { pause = true } } }");
        writeTable("events", R"(hit = { variants = { "steady.wav" }, coalesce = {}, spatial = { near = 5, far = 40 } })");
        writeTable("music", R"(
            forest = { stems = { base = "base.wav", combat = "combat.wav" }, states = { explore = { base = 1, combat = "fight" } } },
            cave = { stems = { base = "combat.wav" } },
        )");
        begin();
        auto client = lua_.createTable();
        addToLua(lua_, client);
        lua_.setGlobal("C", client);
    }

    /// Lines of a module, so that mistakes have one.
    void script(std::string_view code) {
        write("i/script", fmt::format("{}\nreturn true", code));
        EXPECT_TRUE(lua_.require("i/script").has_value());
        lua_.modules_.erase("i/script");
        Audio::i().update(DT);
    }
};
}  // namespace

TEST_F(LuaAudio, PlaysEvents) {
    script(R"(
        C.audio.play("hit")
        C.audio.play("hit", { pos = { 0, 0 }, intensity = 0.5, key = 2 })
        C.audio.play("hit", { pos = { 1000, 0 }, key = 3 })
    )");
    EXPECT_EQ(gains("hit"), (std::vector<f32>{1.0F, 0.5F}));
    EXPECT_EQ(count("hit", PlayResult::TOO_QUIET), 1U);
    script("C.audio.snapshot('paused', true)");
    EXPECT_EQ(level(), vec2f(0.0F));
}

TEST_F(LuaAudio, ControlsTheMusic) {
    script("C.audio.music('forest')");
    EXPECT_NEAR(level(40).x, 0.3F, 0.0001F);
    script("C.audio.music_state('explore', 100)");
    EXPECT_NEAR(level(10).x, 0.1F, 0.0001F);
    script("C.audio.music_param('fight', 0.5)");
    EXPECT_NEAR(level(40).x, 0.2F, 0.0001F);
    script("C.audio.music('cave', { crossfade_ms = 100, sync = 'now' })");
    EXPECT_NEAR(level(10).x, 0.2F, 0.0001F);
    script("C.audio.music(nil, { crossfade_ms = 100 })");
    EXPECT_EQ(level(10).x, 0.0F);
}

TEST_F(LuaAudio, AMistakeHasTheLineOfTheScript) {
    script("\nC.audio.play('hti')");
    EXPECT_EQ(takeError(), R"(i/script.lua:2: there is no event "hti", did you mean "hit"?)");
    script("\n\n\nC.audio.play('hti')");
    EXPECT_TRUE(lua_.errors().empty()) << "once is enough";
    script("\n\nC.audio.play('hit', { poss = { 1, 2 } })");
    EXPECT_EQ(takeError(), R"(i/script.lua:3: options.poss: nothing reads this key, did you mean "pos"?)");
    script("C.audio.music('cave', { sync = 'beat' })");
    EXPECT_EQ(takeError(), R"(i/script.lua:1: options.sync: expected now, bar or loop, got "beat")");
}
