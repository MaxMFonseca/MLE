#include "SmallGame.h"
#include "Zip.h"

/// What we show to people who make games and mods, word for word.

namespace {
/// A game, and a mod that adds a weapon, replaces a picture, changes a function and makes a bow larger
struct GameAndMod : SmallGame {
    std::vector<Zip::File> mod_files{
        {.name = "mod.txt", .content = "id = bob_frost\n"},
        {.name = "weapons/bob_frost_bow.lua", .content = "Data.weapon.bob_frost_bow = { display_name = \"Frost Bow\" }\n"},
        {.name = "weapons/bob_frost_bow.glb", .content = "a model"},
        {.name = "icons/gold.png", .content = "gold of bob"},
        {.name = "ui/game/Hud.patch.lua", .content = R"lua(local Hud = require("ui/game/Hud")
local old = Hud.title
function Hud.title(state) return old(state) .. " (frost)" end
)lua"},
        {.name = "weapons/cinder_bow.patch.lua", .content = "Data.weapon.cinder_bow.model.scale = 1.5\n"},
    };

    GameAndMod() {
        write("game/weapons/cinder_bow.lua", R"lua(Data.weapon.cinder_bow = {
	display_name = "Cinder Bow",
	model = { path = "weapons/1-9.glb#cinder_bow", scale = 1 },
}
)lua");
        write("game/weapons/1-9.glb", "nine models");
        write("game/ui/game/HudTokens.lua", "return { title = \"Wave \" }\n");
        write("game/ui/game/Hud.lua",
              "local tokens = require(\"ui/game/HudTokens\")\nlocal Hud = {}\nfunction Hud.title(state) return tokens.title .. state.wave end\nreturn Hud\n");
        write("game/mle/colors.patch.lua", "require(\"mle/colors\").gold = Color(\"#FFC83C\")\n");
    }
    [[nodiscard]] f32 scale() const { return data().weapons.at("cinder_bow").model.value_or(Model{}).scale; }
};
}  // namespace

TEST(Examples, AGameAndAMod) {
    for (const bool is_zip : {false, true}) {
        GameAndMod w;
        if (is_zip) {
            w.write("user/mods/bob_frost.zip", Zip{w.mod_files}.bytes);
        } else {
            for (const auto& file : w.mod_files) {
                w.write("user/mods/bob_frost/" + file.name, file.content);
            }
        }
        w.start();
        EXPECT_EQ(w.data().weapons.at("bob_frost_bow").display_name, "Frost Bow");
        EXPECT_EQ(w.scale(), 1.5F);
        EXPECT_EQ(World::text("icons/gold.png"), "gold of bob");
        EXPECT_EQ(w.eval("require(\"ui/game/Hud\").title({ wave = 5 })"), "\"Wave 5 (frost)\"");
        EXPECT_EQ(w.eval("Colors.gold == Color(\"#FFC83C\")"), "true") << "The game changes a file of the engine";
        EXPECT_EQ(w.errors() + w.problems(), "");
        EXPECT_TRUE(Mods::i().all().at(0).is_new) << "It is on at once, and the player sees that it is new";
    }
}

/// When two mods change different numbers, both count. When it is the same number, the higher mod wins.
TEST(Examples, TwoModsChangeAWeapon) {
    GameAndMod w;
    w.mod("bob_frost", "weapons/cinder_bow.patch.lua", "Data.weapon.cinder_bow.model.scale = 1.5\n");
    w.mod("carl_ice", "weapons/cinder_bow.patch.lua", "Data.weapon.cinder_bow.damage = 12\n");
    w.start();
    EXPECT_EQ(w.scale(), 1.5F);
    EXPECT_EQ(w.data().weapons.at("cinder_bow").damage, 12);

    w.mod("carl_ice", "weapons/cinder_bow.patch.lua", "Data.weapon.cinder_bow.model.scale = 2\n");
    w.start();
    EXPECT_EQ(w.scale(), 2);
    const std::string path = "weapon.cinder_bow.model.scale";
    const auto changes = w.lua->history("data", {path})[path];
    std::string answer;  // To "why weapon.cinder_bow.model.scale" in the console
    for (const auto& change : changes) {
        answer += fmt::format("{}: {}\n", w.lua->whereIs(path, change.file), change.text);
    }
    EXPECT_EQ(answer,
              "weapons/cinder_bow.lua:3: 1\n"
              "mods/bob_frost/weapons/cinder_bow.patch.lua:1: 1.5\n"
              "mods/carl_ice/weapons/cinder_bow.patch.lua:1: 2\n");
}

TEST(Examples, TheReadme) {
    struct Enemy {
        FileName model;
        f32 health = 1.0F;
        f32 speed = 1.0F;

        void read(lua::TableReader& r) {
            r.req("model", model);
            r.req("health", health, {.min = 1});
            r.opt("speed", speed, {.min = 0});
        }
    };
    struct Enemies {
        std::map<std::string, Enemy> enemies;

        void read(lua::TableReader& r) { r.opt("enemy", enemies); }
    };
    World w;
    w.write("game/data.lua", "return require_all(\"enemies\")\n");
    w.write("game/enemies/wolf.lua", "Data.enemy.wolf = { model = \"enemies/wolf.glb\", health = 40, sped = 5.5 }\n");
    w.write("game/enemies/wolf.glb", "a model");
    w.mod("bob_frost", "enemies/wolf.patch.lua", "Data.enemy.wolf.health = 80\n");
    w.start();
    const auto table_r = w.lua->require("data");
    ASSERT_TRUE(table_r.has_value());
    EXPECT_EQ(lua::read<Enemies>(*table_r).value_or(Enemies{}).enemies.at("wolf").health, 80);
    EXPECT_EQ(w.errors(), "enemies/wolf.lua:1: enemy.wolf.sped: nothing reads this key, did you mean \"speed\"?\n");
}

TEST(Examples, Mistakes) {
    GameAndMod w;
    w.write("game/ui/Menu.lua", "-- The menu\n\nlocal Hud = require(\"ui/Hub\")\nreturn { hud = Hud }\n");
    w.mod("bob_frost", "weapons/cinder_bow.patch.lua", "Data.weapon.cinder_bow.model.scale = \"1.5\"\n");
    w.start();
    EXPECT_EQ(w.scale(), 1) << "The file of the game stands in for the one with the mistake";
    EXPECT_FALSE(w.lua->require("ui/Menu").has_value());
    EXPECT_EQ(w.errors(),
              "mods/bob_frost/weapons/cinder_bow.patch.lua is not used because of these mistakes\n"
              "mods/bob_frost/weapons/cinder_bow.patch.lua:1: weapon.cinder_bow.model.scale: expected a number, got \"1.5\"\n"
              "ui/Menu.lua:3: there is no file \"ui/Hub.lua\", did you mean \"ui/Hud.lua\"?\n");
}
