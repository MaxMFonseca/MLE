#include <map>
#include <string>

#include "World.h"

/// What we show to people who make games and mods, word for word.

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
