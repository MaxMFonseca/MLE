#include <map>
#include <random>

#include "World.h"

namespace {
struct Weapon {
    std::string name;
    f32 damage = 0.0F;

    void read(lua::TableReader& r) {
        r.req("name", name);
        r.opt("damage", damage, {.min = 0, .max = 1000});
    }
};
struct GameData {
    std::map<std::string, Weapon> weapons;

    void read(lua::TableReader& r) { r.opt("weapon", weapons); }
};

/// What a mod may write into a file
struct ModFile {
    std::string name;
    std::vector<std::string> contents;
};

std::vector<ModFile> modFiles() {
    const std::string wrong_syntax = "oops";
    return {
        {"lib/ice.lua", {R"(return { cold = 5 })", R"(return { cold = -5 })", R"(return { cold = "5" })", wrong_syntax}},
        {"lib/ice.patch.lua", {R"(require("lib/ice").cold = require("lib/ice").cold * 2)", R"(require("lib/ice").cold = -1)", wrong_syntax}},
        {"menu.patch.lua", {R"(require("menu").title = "Better")", wrong_syntax}},
        {"shop.patch.lua", {R"(require("shop").price = 3)", R"(require("lib/ice").cold = require("lib/ice").cold * 3)", wrong_syntax}},
        {"weapons/axe.lua",
         {
             R"(Data.weapon.axe = { name = "Axe", damage = require("lib/ice").cold + 3 })",
             R"(Data.weapon.axe = { name = "Axe", damage = -3 })",
             R"(Data.weapon.staff = { name = "Second" })",
             R"(if require("lib/ice").cold == 5 then Data.weapon.bow = { name = "Second" } else Data.weapon.axe = { name = "Axe" } end)",
             R"(return 5)",
         }},
        {"weapons/bow.lua",
         {
             R"(Data.weapon.bow = { name = "Bow", damage = 20 })",
             R"(Data.weapon.bow = { name = "Bow", damage = require("lib/ice").cold })",
             R"(Data.weapon.bow = { name = "Bow", damage = -20 })",
             R"(Data.weapon.bow = { name = "Bow", dammage = 20 })",
             R"(Data.weapon.bow = { damage = 20 })",
             R"(Data.weapon.club = { name = "Club" })",
             R"(error("no"))",
             "",
             wrong_syntax,
         }},
        {"weapons/bow.patch.lua",
         {
             R"(Data.weapon.bow.damage = Data.weapon.bow.damage * 2)",
             R"(Data.weapon.bow.damage = Data.weapon.bow.damage - 30)",
             R"(Data.weapon.bow.damage = require("lib/ice").cold)",
             R"(Data.weapon.bow.damage = { 5 })",
             R"(Data.weapon.bow.name = nil)",
             R"(Data.weapon.bow = nil)",
             R"(require("lib/ice").cold = 7 Data.weapon.bow.damage = -1)",
             wrong_syntax,
         }},
        {"weapons/staff.patch.lua",
         {
             R"(require("lib/ice").cold = require("lib/ice").cold + 2)",
             R"(require("lib/ice").cold = 9 Data.weapon.staff.damage = -9)",
             R"(Data.weapon.staff.damage = require("weapons/bow").weapon.bow.damage)",
             wrong_syntax,
         }},
        {"data.patch.lua",
         {
             R"(for _, weapon in pairs(Data.weapon) do weapon.damage = weapon.damage + 1 end)",
             R"(for _, weapon in pairs(Data.weapon) do weapon.damage = weapon.damage - 15 end)",
             R"(Data.weapon.new = { name = 5 })",
             R"(Data.weapon.staff = nil)",
         }},
    };
}

GameData readData(const World& w) {
    const auto table_r = w.lua->require("data");
    return table_r ? lua::read<GameData>(*table_r).value_or(GameData{}) : GameData{};
}

/// What the game has and what it says, in any order
std::string stateOf(const World& w, const GameData& data) {
    std::string ret = fmt::format("{}, price {}\n", w.eval("require(\"menu\").title"), w.eval("require(\"shop\").price"));
    for (const auto& [id, weapon] : data.weapons) {
        ret += fmt::format("{}: {}, {}\n", id, weapon.name, weapon.damage);
    }
    const auto errors = w.errors();
    auto lines = split(errors, '\n');
    std::ranges::sort(lines);
    return ret + fmt::format("{}", fmt::join(lines, "\n"));
}

/// Some people work on their mods, and somebody looks at the game after each change. It goes on with live reload or starts again.
std::vector<std::string> statesOf(usize mod_count, bool with_starts) {
    World w;
    w.write("game/menu.lua", "return { title = \"Game\" }\n");
    w.write("game/shop.lua", "return { price = require(\"lib/ice\").cold }\n");
    w.write("game/data.lua", "require(\"lib/ice\")\nreturn require_all(\"weapons\")\n");
    w.write("game/lib/ice.lua", "return { cold = 1 }\n");
    w.write("game/weapons/bow.lua", "Data.weapon.bow = { name = \"Bow\", damage = 10 }\n");
    w.write("game/weapons/staff.lua", "Data.weapon.staff = { name = \"Staff\", damage = require(\"lib/ice\").cold }\n");
    std::vector<std::string> mods{"alice", "bob", "carl", "dora"};
    mods.resize(mod_count);
    for (const auto& mod : mods) {
        w.mod(mod, "readme.txt", "");
    }

    std::mt19937 random{4};  // NOLINT(bugprone-random-generator-seed) A mistake has to come again.
    const auto any_of = [&](const auto& list) -> const auto& { return list[random() % list.size()]; };
    const auto files = modFiles();
    const auto change_something = [&] {
        const auto& mod = any_of(mods);
        const auto& file = any_of(files);
        if (random() % 4 == 0) {
            w.remove(fmt::format("user/mods/{}/{}", mod, file.name));
        } else {
            w.mod(mod, file.name, any_of(file.contents));
        }
    };
    GameData data;
    std::vector<std::string> ret;
    for (int i = 0; i < 100; ++i) {
        change_something();
        if (i == 0 || with_starts) {
            w.start();
            std::ignore = w.lua->require("menu");  // Nothing else needs it.
            std::ignore = w.lua->require("shop");  // Before the data, so patches of weapons come too late for it.
            data = readData(w);
        } else {
            w.update();
            data = std::ranges::contains(w.loaded, "data.lua") ? readData(w) : data;
        }
        ret.push_back(stateOf(w, data));
    }
    return ret;
}
}  // namespace

/// Every kind of mistake is in there, but no module is ever without a file that works. So nothing of an older version may stay, and nothing
/// may add up. And reading always ends, although it runs the files again and again to find out who is wrong.
TEST(ManyMistakes, LiveReloadIsLikeANewStart) {
    for (const usize mod_count : {1U, 4U}) {
        const auto live = statesOf(mod_count, false);
        const auto started = statesOf(mod_count, true);
        for (usize i = 0; i < live.size(); ++i) {
            ASSERT_EQ(live[i], started[i]) << "With " << mod_count << " mods, after change " << i;
        }
    }
}
