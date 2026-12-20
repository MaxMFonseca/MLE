#include "../lua/LuaTest.h"
#include "World.h"
#include "mle/audio/Tables.h"

using namespace mle::audio;

namespace {
/// The three files are in the same folder as the sounds.
class AudioTables : public LuaTest {
  protected:
    using Errors = std::vector<std::string>;

    void SetUp() override {
        LuaTest::SetUp();
        std::filesystem::create_directories(dir_ / "game" / "sounds");
        for (const auto* name : {"hurt_01", "hurt_02", "base", "combat"}) {
            std::ofstream{dir_ / "game" / "sounds" / (std::string{name} + ".wav")} << "sound";
        }
    }

    Tables read() { return Tables::read(lua_); }
    /// Reads them again, and returns what is wrong.
    Errors errorsOf(const std::string& module, std::string_view code) {
        write(module, code);
        Lua lua;
        lua.init();
        std::ignore = Tables::read(lua);
        auto errors = lua.errors();
        std::ranges::sort(errors);
        return errors;
    }
};
}  // namespace

TEST_F(AudioTables, SayWhatAGameWrites) {
    write("audio/buses", R"(return {
        master = { limiter_db = -2 },
        combat = { parent = "sfx", voices = 16, gain_db = -3 },
        ui = { protected = true },
        snapshots = { paused = { sfx = { pause = true }, music = { lowpass_hz = 900, gain_db = -6 } } },
    })");
    write("audio/events", R"(return {
        ["combat.enemy_hurt"] = {
            bus = "combat", priority = 200,
            variants = { "sounds/hurt_01.wav", "sounds/hurt_02.wav" }, pick = "in_order",
            volume = { 0.9, 1.1 }, pitch = 0.95,
            limit = { instances = 4, cooldown_ms = 40, steal = "oldest" },
            coalesce = { window_ms = 70 },
            spatial = { near = 6, far = 40, pan = 0.5 },
            duck = { bus = "music", gain_db = -4 },
        },
    })");
    write("audio/music", R"(return {
        forest = {
            volume = 0.7, bpm = 120, beats = 3,
            stems = { base = "sounds/base.wav", combat = "sounds/combat.wav" },
            states = { explore = { base = 1, combat = "danger" }, picker = { base = 0.5 } },
        },
    })");
    const auto [buses, events, tracks] = read();
    EXPECT_TRUE(lua_.errors().empty()) << lua_.errors().front();

    EXPECT_EQ(buses.master.limiter_db, -2.0F);
    EXPECT_EQ(buses.buses.at("combat").parent, "sfx");
    EXPECT_EQ(buses.buses.at("combat").voices, 16U);
    EXPECT_FALSE(buses.buses.at("combat").volume);
    EXPECT_TRUE(buses.buses.at("ui").volume) << "nobody has to say so for the usual ones";
    EXPECT_TRUE(buses.snapshots.at("paused").at("sfx").pause);
    EXPECT_EQ(buses.snapshots.at("paused").at("music").lowpass_hz, 900.0F);

    const auto& hurt = events.at("combat.enemy_hurt");
    EXPECT_EQ(hurt.variants.size(), 2U);
    EXPECT_EQ(hurt.pick, Pick::IN_ORDER);
    EXPECT_EQ(hurt.volume.max, 1.1F);
    EXPECT_EQ(hurt.pitch.min, 0.95F);
    EXPECT_EQ(hurt.pitch.max, 0.95F);
    EXPECT_EQ(hurt.limit.steal, Steal::OLDEST);
    EXPECT_EQ(hurt.coalesce.value_or(EventDef::Coalesce{}).window_ms, 70.0F);
    EXPECT_EQ(hurt.spatial.value_or(EventDef::Spatial{}).near, 6.0F);
    EXPECT_EQ(hurt.duck.value_or(EventDef::Ducking{}).bus, "music");

    const auto& forest = tracks.at("forest");
    EXPECT_EQ(forest.beats, 3U);
    EXPECT_EQ(forest.states.at("explore").at("combat").param, "danger");
    EXPECT_EQ(forest.states.at("picker").at("base").gain, 0.5F);
}

TEST_F(AudioTables, AGameNeedsNone) {
    const auto [buses, events, tracks] = read();
    EXPECT_TRUE(lua_.errors().empty());
    EXPECT_TRUE(buses.buses.contains("sfx"));
    EXPECT_TRUE(events.empty());
    EXPECT_TRUE(tracks.empty());
}

TEST_F(AudioTables, EveryMistakeOfTheBusesHasItsLine) {
    EXPECT_EQ(errorsOf("audio/buses", R"(return {
    master = { limiter_db = 3 },
    music = { parent = "mastr" },
    combat = { parent = "magic", voices = 0, volum = true },
    magic = { parent = "combat" },
    ui = { gain_db = "loud" },
    5,
    snapshots = {
        paused = { sfxx = { pause = true }, music = { lowpass_hz = 5 } },
        loud = { master = { gain_db = 3 } },
    },
})"),
              (Errors{
                  "audio/buses.lua:10: buses.snapshots.loud.master.gain_db: the master can only get quieter",
                  "audio/buses.lua:2: buses.master.limiter_db: expected a number from -40 to 0, got 3",
                  "audio/buses.lua:3: buses.music.parent: there is no bus \"mastr\", did you mean \"master\"?",
                  "audio/buses.lua:4: buses.combat.parent: this way goes in a circle and never gets to the master",
                  "audio/buses.lua:4: buses.combat.voices: expected a number from 1 to 512, got 0",
                  "audio/buses.lua:4: buses.combat.volum: nothing reads this key, did you mean \"volume\"?",
                  "audio/buses.lua:6: buses.ui.gain_db: expected a number, got \"loud\"",
                  "audio/buses.lua:7: buses[1]: nothing reads this key",
                  "audio/buses.lua:9: buses.snapshots.paused.music.lowpass_hz: expected a number from 20 to 20000, got 5",
                  "audio/buses.lua:9: buses.snapshots.paused.sfxx: there is no bus \"sfxx\", did you mean \"sfx\"?",
              }));
}

TEST_F(AudioTables, EveryMistakeOfTheEventsHasItsLine) {
    EXPECT_EQ(errorsOf("audio/events", R"(return {
    ["combat.enemy_hurt"] = {
        bus = "sfx",
        priority = "high",
        variants = { "sounds/hurt_01.wav", "sounds/hrt_02.wav" },
        pick = "shufle",
        volume = { 0.9, 1.1, 1.2 },
        pitch = 0,
        limit = { instances = 0, steal = "loudest" },
        spatial = { near = 10, far = 5 },
        duck = { bus = "music" },
        coalesce = { max_gain = 0.5 },
    },
    ui_select = {
        volume = "loud",
        volumne = 1,
        duck = { gain_db = 3 },
    },
    ui_back = { bus = "sfxs", variants = { "sounds/hurt_01.wav" }, duck = { bus = "musik" } },
})"),
              (Errors{
                  "audio/events.lua:10: events[\"combat.enemy_hurt\"].spatial.far: has to be larger than near, but 5 is not larger than 10",
                  "audio/events.lua:12: events[\"combat.enemy_hurt\"].coalesce.max_gain: expected a number from 1 to 4, got 0.5",
                  "audio/events.lua:14: events.ui_select.variants: this key has to be there",
                  "audio/events.lua:15: events.ui_select.volume: expected a number from 0 to 4, or two like { 0.9, 1.1 }, got \"loud\"",
                  "audio/events.lua:16: events.ui_select.volumne: nothing reads this key, did you mean \"volume\"?",
                  "audio/events.lua:17: events.ui_select.duck.bus: this key has to be there",
                  "audio/events.lua:17: events.ui_select.duck.gain_db: expected a number from -80 to 0, got 3",
                  "audio/events.lua:19: events.ui_back.bus: there is no bus \"sfxs\", did you mean \"sfx\"?",
                  "audio/events.lua:19: events.ui_back.duck.bus: there is no bus \"musik\", did you mean \"music\"?",
                  "audio/events.lua:4: events[\"combat.enemy_hurt\"].priority: expected a whole number, got \"high\"",
                  "audio/events.lua:5: events[\"combat.enemy_hurt\"].variants[2]: there is no file \"sounds/hrt_02.wav\", did you mean \"sounds/hurt_02.wav\"?",
                  "audio/events.lua:6: events[\"combat.enemy_hurt\"].pick: expected shuffle, random or in_order, got \"shufle\"",
                  "audio/events.lua:7: events[\"combat.enemy_hurt\"].volume: expected a number from 0 to 4, or two like { 0.9, 1.1 }, got a table",
                  "audio/events.lua:8: events[\"combat.enemy_hurt\"].pitch: expected at least 0.1, got 0",
                  "audio/events.lua:9: events[\"combat.enemy_hurt\"].limit.instances: expected at least 1, got 0",
                  "audio/events.lua:9: events[\"combat.enemy_hurt\"].limit.steal: expected quietest, oldest or none, got \"loudest\"",
              }));
}

TEST_F(AudioTables, EveryMistakeOfTheMusicHasItsLine) {
    EXPECT_EQ(errorsOf("audio/music", R"(return {
    forest = {
        bus = 5,
        bpm = 1000,
        stems = { base = "sounds/base.wav", combat = "sounds/cmbat.wav", danger = 7 },
        states = {
            explore = { base = {}, comba = 1 },
            picker = "base",
        },
    },
    cave = "sounds/base.wav",
    [""] = { stems = { base = "sounds/base.wav" } },
})"),
              (Errors{
                  "audio/music.lua:11: music.cave: expected a table, got \"sounds/base.wav\"",
                  "audio/music.lua:12: music[\"\"]: nothing reads this key",
                  "audio/music.lua:3: music.forest.bus: expected a text, got 5",
                  "audio/music.lua:4: music.forest.bpm: expected a number from 20 to 400, got 1000",
                  "audio/music.lua:5: music.forest.stems.combat: there is no file \"sounds/cmbat.wav\", did you mean \"sounds/combat.wav\"?",
                  "audio/music.lua:5: music.forest.stems.danger: expected the name of a file, got 7",
                  "audio/music.lua:7: music.forest.states.explore.base: expected a number from 0 to 4, or the name of a parameter, got a table",
                  "audio/music.lua:7: music.forest.states.explore.comba: there is no stem \"comba\", did you mean \"combat\"?",
                  "audio/music.lua:8: music.forest.states.picker: expected a table, got \"base\"",
              }));
}

TEST_F(AudioTables, MistakesInSeveralFilesHaveTheirLinesToo) {
    write("audio/buses", "return { music = { volum = true } }");
    write("audio/events", "return { jump = { variants = {}, limi = {} } }");
    EXPECT_EQ(errorsOf("audio/music", "return {\n cave = { stems = {}, volume = 5 } }"),
              (Errors{
                  "audio/buses.lua:1: buses.music.volum: nothing reads this key, did you mean \"volume\"?",
                  "audio/events.lua:1: events.jump.limi: nothing reads this key, did you mean \"limit\"?",
                  "audio/music.lua:2: music.cave.volume: expected a number from 0 to 4, got 5",
              }));
}

TEST_F(AudioTables, AMessageStaysUntilTheMistakeIsRepaired) {
    write("audio/buses", "return { ui = { parent = 'nowhere' } }");
    std::ignore = read();
    EXPECT_EQ(lua_.reload({"something/else.lua"}), std::vector<std::string>{"audio/buses.lua"}) << "so somebody reads it again";
    write("audio/buses", "return { ui = { parent = 'sfx' } }");
    std::ignore = lua_.reload({"audio/buses.lua"});
    std::ignore = read();
    EXPECT_TRUE(lua_.reload({"something/else.lua"}).empty());
}

TEST_F(AudioTables, AMistakeOnlyCostsWhatIsWrong) {
    write("audio/buses", R"(return {
    a = { parent = "b" }, b = { parent = "a", gain_db = -5 }, lost = { parent = "nowhere" },
    snapshots = { paused = { sfx = { pause = 1, gain_db = -3 }, nowhere = { pause = true } } },
})");
    write("audio/events",
          R"(return { hit = { bus = "nowhere", variants = { "sounds/hurt_01.wav" }, volume = "loud", limit = { instances = 4, steal = 1 } } })");
    const auto [buses, events, _] = read();
    EXPECT_EQ(lua_.errors().size(), 7U);
    EXPECT_EQ(buses.buses.at("b").gain_db, -5.0F);
    EXPECT_EQ(buses.buses.at("lost").parent, MASTER_NAME);
    EXPECT_EQ(buses.snapshots.at("paused").at("sfx").gain_db, -3.0F);
    EXPECT_FALSE(buses.snapshots.at("paused").contains("nowhere"));
    EXPECT_EQ(events.at("hit").bus, "sfx");
    EXPECT_EQ(events.at("hit").volume.min, 1.0F);
    EXPECT_EQ(events.at("hit").limit.instances, 4U);
}

TEST_F(AudioTables, MoreBusesThanTheMixerHasAreLeftOut) {
    write("audio/buses", "local buses = {} for i = 10, 50 do buses['b' .. i] = { parent = 'b10' } end buses.b10 = {} return buses");
    EXPECT_EQ(read().buses.buses.size(), 31U);
    EXPECT_EQ(lua_.errors().size(), 13U) << "one for each that is too much";
}

TEST(AudioTablesOfMods, AMistakeIsNotTheOneOfTheGame) {
    World w;
    w.write("game/hurt.wav", "sound");
    w.write("game/audio/events.lua", "return {\n\thurt = { variants = { \"hurt.wav\" }, bus = \"ui\" },\n}");
    const auto errors_with = [&](std::string_view change) {
        w.mod("bob", "audio/events.patch.lua", fmt::format("local events = require(\"audio/events\")\n\n{}", change));
        w.start();
        EXPECT_EQ(Tables::read(*w.lua).events.at("hurt").variants, std::vector{FileName{"hurt.wav"}});
        return w.errors();
    };
    EXPECT_EQ(errors_with("events.hurt.variants = { \"bobs.wav\" }"),
              "mods/bob/audio/events.patch.lua is not used because of these mistakes\n"
              "mods/bob/audio/events.patch.lua:3: events.hurt.variants[1]: there is no file \"bobs.wav\"\n");
    EXPECT_EQ(errors_with("events.hurt.bus = \"sfxs\""),
              "mods/bob/audio/events.patch.lua:3: events.hurt.bus: there is no bus \"sfxs\", did you mean \"sfx\"?\n");
}
