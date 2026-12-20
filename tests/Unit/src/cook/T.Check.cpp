#include "Glb.h"
#include "World.h"
#include "mle/cook/Check.h"

namespace {
/// A game with one Lua file
struct Game {
    World w;

    explicit Game(std::string_view code) {
        w.write("game/ui/Hud.lua", code);
        write("ui/heart.png", png({1, 1}, {vec4u8{255}}));
        w.write("game/sounds/hit.wav", "x");
        write("enemies/orc.glb", orc().bytes());
    }
    void write(const std::string& name, const Bytes& bytes) { w.write("game/" + name, {rAs<const char*>(bytes.data()), bytes.size()}); }

    /// One line for each message
    std::string check() {
        w.start();
        return fmt::format("{}\n", fmt::join(cook::findWrongNames(), "\n"));
    }
};
}  // namespace

TEST(CookCheck, FindsWrongNamesInLuaFiles) {
    Game game{R"(return {
    icon = "ui/hart.png",
    model = "enemies/orc.glb#Orc", clip = 'enemies/orc.glb#Bwo',
    sound = [[sounds/Hit.wav]], waves = [[sounds/Sea.ogg]],
    dead = "enemies/orcs.glb#Orc",
    big = "enemies/wolf.glb#" .. "Wolf",
    part = "ui/heart.png#left",
})"};
    game.w.write("game/ui/Hud.patch.lua", "local a = \"heart.png\"");
    game.w.mod("bob", "ui/Hud.lua", "local a = \"mle/fonts/Mono.ttf\"");
    EXPECT_EQ(game.check(),
              "mods/bob/ui/Hud.lua:1: there is no file \"mle/fonts/Mono.ttf\"\n"
              "ui/Hud.lua:2: there is no file \"ui/hart.png\", did you mean \"ui/heart.png\"?\n"
              "ui/Hud.lua:3: enemies/orc.glb: there is no part \"Bwo\", did you mean \"Bow\"? There are: Orc, Bow, baseColor, normal, Skin\n"
              "ui/Hud.lua:4: there is no file \"sounds/Hit.wav\", did you mean \"sounds/hit.wav\"?\n"
              "ui/Hud.lua:4: there is no file \"sounds/Sea.ogg\"\n"
              "ui/Hud.lua:5: there is no file \"enemies/orcs.glb\", did you mean \"enemies/orc.glb\"?\n"
              "ui/Hud.lua:6: there is no file \"enemies/wolf.glb\"\n"
              "ui/Hud.lua:7: ui/heart.png: there is no part \"left\", and no other one\n"
              "ui/Hud.patch.lua:1: there is no file \"heart.png\", did you mean \"ui/heart.png\"?\n");
}

/// Nobody reads a list in which half of the lines are wrong.
TEST(CookCheck, OtherTextsAreNoNames) {
    Game game{R"(
    -- "ui/gone.png"
    local a = "ui/" .. name .. ".png"
    local b = name .. "_big.png" .. "x"
    local c = "enemies/orc.glb#" .. clip
    local d = ("ui/%d.png"):format(5)
    local e = "https://example.com/a.png"
    local f = "Cannot read a.png"
    local g = { match = "ui/**.png" }
    local h = "/ui/gone.png"
    local i = "ui/gone.png" .. ".bak"
    local j = "gone.txt"
    local function model(file) return "enemies/" .. file end
    local k = model("orc.glb")
    )"};
    EXPECT_EQ(game.check(), "\n");
}

/// A cooked file may be older than its source, and in a release there is no source.
TEST(CookCheck, LooksIntoTheRightFile) {
    Game game{"local a, b = \"enemies/orc.glb#Bow\", \"enemies/orc.glb#Walk\""};
    game.w.layers.push_back({.name = "game", .path = game.w.dir / "cooked"});
    const auto write_cooked = [&](const Glb& glb) {
        const auto bytes_r = Sources{.files = {{"enemies/orc.glb", glb.bytes()}}}.cook("enemies/orc.glb");
        game.w.write("cooked/enemies/orc.glb.cooked", {rAs<const char*>(bytes_r->data()), bytes_r->size()});
    };
    auto other = orc();
    auto& clip = other.lists["animations"][0];
    clip.replace(clip.find("Bow"), 3, "Walk");
    write_cooked(other);
    EXPECT_EQ(game.check(), "ui/Hud.lua:1: enemies/orc.glb: there is no part \"Walk\". There are: Orc, Bow, baseColor, normal, Skin\n");
    game.w.remove("game/enemies/orc.glb");
    EXPECT_EQ(game.check(), "ui/Hud.lua:1: enemies/orc.glb: there is no part \"Bow\". There are: Orc, Walk, baseColor, normal, Skin\n");

    game.w.write("cooked/enemies/orc.glb.cooked", "x");
    EXPECT_EQ(game.check(),
              "ui/Hud.lua:1: enemies/orc.glb: this is no cooked file, or only a part of one\nui/Hud.lua:1: enemies/orc.glb: this is no cooked file, or only a "
              "part of one\n");
}

/// A mod may replace a model, or only what is cooked of it. Nothing that the game has for its own one counts then.
TEST(CookCheck, KnowsWhatAModHasReplaced) {
    Game game{"local a, b = \"enemies/orc.glb#Bow\", \"enemies/orc.glb#Walk\""};
    game.w.write("game/enemies/orc.glb.lua", "return { clips = { Bow = { loop = false } } }");
    auto other = orc();
    auto& clip = other.lists["animations"][0];
    clip.replace(clip.find("Bow"), 3, "Walk");
    const std::string expected = "ui/Hud.lua:1: enemies/orc.glb: there is no part \"Bow\". There are: Orc, Walk, baseColor, normal, Skin\n";
    const auto bytes = other.bytes();
    game.w.mod("bob", "enemies/orc.glb", {rAs<const char*>(bytes.data()), bytes.size()});
    EXPECT_EQ(game.check(), expected);
    const auto cooked_r = Sources{.files = {{"enemies/orc.glb", bytes}}}.cook("enemies/orc.glb");
    game.w.remove("user/mods/bob/enemies/orc.glb");
    game.w.mod("bob", "enemies/orc.glb.cooked", {rAs<const char*>(cooked_r->data()), cooked_r->size()});
    EXPECT_EQ(game.check(), expected);
}

/// Somebody who gives only the folder of a game does not have the files of the engine there.
TEST(CookCheck, LeavesOutTheEngineWhenItIsNotThere) {
    const Game game{"local a, b = \"mle/gone.png\", \"ui/gone.png\""};
    const ServiceScope<Jobs> jobs{Jobs::CI{.workers = 0}};
    const ServiceScope<Files> files{std::vector{Files::Layer{.name = "game", .path = game.w.dir / "game"}}};
    EXPECT_EQ(cook::findWrongNames(), std::vector<std::string>{"ui/Hud.lua:1: there is no file \"ui/gone.png\""});
}
