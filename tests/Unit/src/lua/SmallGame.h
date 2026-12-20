#pragma once

#include <map>
#include <optional>
#include <string>
#include <vector>

#include "World.h"

/// A game with everything that mods like to change: weapons, enemies and where they appear, some UI, sounds and pictures.
struct Model {
    FileName path;
    f32 scale = 1.0F;
    std::string shader;
    std::map<std::string, FileName> animations;

    void read(lua::TableReader& r) {
        r.req("path", path);
        r.opt("scale", scale, {.min = 0});
        r.opt("shader", shader);
        r.opt("animations", animations);
    }
};
struct Weapon {
    std::string display_name;
    FileName icon;
    f32 damage = 1.0F;
    std::optional<Model> model;
    std::vector<std::string> skills;
    lua::Fn on_hit;

    void read(lua::TableReader& r) {
        r.req("display_name", display_name);
        r.opt("icon", icon);
        r.opt("damage", damage, {.min = 0, .max = 1000});
        r.opt("model", model);
        r.opt("skills", skills, {.kind = "skill"});  // { "fireball" } needs a Data.skill.fireball.
        r.opt("on_hit", on_hit);
    }
};
struct Skill {
    f32 attack_speed = 1.0F;
    std::map<std::string, FileName> audio;
    sol::table tuning;  // Only for the function
    lua::Fn on_use;

    void read(lua::TableReader& r) {
        r.opt("attack_speed", attack_speed, {.min = 0});
        r.opt("audio", audio);
        r.opt("tuning", tuning);
        r.opt("on_use", on_use);
    }
};
struct Entity {
    f32 hp = 1.0F;
    f32 speed = 0.0F;
    bool enemy = false;
    std::optional<Model> model;

    void read(lua::TableReader& r) {
        r.opt("hp", hp, {.min = 1});
        r.opt("speed", speed);
        r.opt("enemy", enemy);
        r.opt("model", model);
        if (speed > hp) {
            r.fail("speed", "has to be smaller than hp");
        }
    }
};
struct Spawn {
    std::string name;
    f32 weight = 1.0F;
    int pack_min = 1;
    int pack_max = 1;

    void read(lua::TableReader& r) {
        r.req("name", name, {.kind = "entity"});
        r.opt("weight", weight, {.min = 0});
        r.opt("pack_min", pack_min);
        r.opt("pack_max", pack_max);
    }
};
struct Wave {
    std::vector<Spawn> enemies;

    void read(lua::TableReader& r) { r.opt("enemies", enemies); }
};
struct Biome {
    std::vector<Wave> wave_table;

    void read(lua::TableReader& r) { r.opt("wave_table", wave_table); }
};
struct GameData {
    std::map<std::string, Weapon> weapons;
    std::map<std::string, Skill> skills;
    std::map<std::string, Entity> entities;
    std::map<std::string, Biome> biomes;

    void read(lua::TableReader& r) {
        r.opt("weapon", weapons);
        r.opt("skill", skills);
        r.opt("entity", entities);
        r.opt("biome", biomes);
    }
};

struct SmallGame : World {
    SmallGame() {
        write("game/data.lua", "return require_all(\"weapons\", \"enemies\", \"game\")\n");
        write("game/weapons/bows.glb", "model");
        write("game/weapons/cinder_bow.lua",
              "Data.weapon.cinder_bow = {\n"
              "\tdisplay_name = \"Cinder Bow\",\n"
              "\tdamage = 10,\n"
              "\tmodel = { path = \"weapons/bows.glb#cinder_bow\", scale = 1 },\n"
              "\tskills = { \"fireball\" },\n"
              "}\n");
        write("game/weapons/skills.lua", "Data.skill.fireball = { attack_speed = 2 }\nData.skill.ice = { attack_speed = 3 }\n");
        write("game/enemies/skitters.lua",
              "Data.entity.thorn_skitter = { hp = 5, speed = 2, enemy = true }\n"
              "Data.entity.goblin = { hp = 7, speed = 1, enemy = true }\n"
              "Data.entity.shrine = {}\n");
        write("game/game/biomes/forest.lua",
              "Data.biome.forest = {\n"
              "\twave_table = {\n"
              "\t\t{ enemies = { { name = \"goblin\" } } },\n"
              "\t\t{ enemies = {\n"
              "\t\t\t{ name = \"thorn_skitter\" },\n"
              "\t\t\t{ name = \"goblin\", weight = 2 },\n"
              "\t\t} },\n"
              "\t},\n"
              "}\n");
        write("game/languages.lua", "return require_all(\"languages\")\n");
        write("game/languages/en.lua", "Data.en.start_game = \"Start game\"\nData.en.cinder_bow = \"Cinder Bow\"\n");
        write("game/ui/Hud.lua",
              "local Hud = {}\nfunction Hud.title(text) return \"game \" .. text end\nfunction Hud.boss() return \"boss\" end\nreturn Hud\n");
        write("game/ui/Minimap.lua", "return { size = 100 }\n");
        write("game/ui/Menu.lua", "return function(text) return { { text = text } } end\n");
        write("game/icons/gold.png", "gold");
        write("game/sounds/select.wav", "sound");
    }

    /// What the game reads at its start. Everything that is wrong with it is in errors() after that.
    [[nodiscard]] GameData data() const {
        const auto table_r = lua->require("data");
        EXPECT_TRUE(table_r.has_value()) << errors();
        return table_r ? lua::read<GameData>(*table_r).value_or(GameData{}) : GameData{};
    }
};
