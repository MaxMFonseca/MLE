#include "LuaTest.h"
#include "World.h"

namespace {
using Names = std::vector<std::string>;

class LuaReloadTest : public LuaTest {
  protected:
    Names change(const std::string& module, std::string_view code) { return lua_.reload(write(module, code)); }
};

/// Two enemies with the same table from another module, and a weapon
struct Zoo : World {
    Zoo() {
        write("game/data.lua", "return require_all(\"weapons\", \"enemies\")\n");
        write("game/base.lua", "return { stats = { hp = 100 } }\n");
        write("game/weapons/bow.lua", "Data.weapon.bow = { damage = 10 }\n");
        write("game/enemies/wolf.lua", "Data.enemy.wolf = { hp = 10, stats = require(\"base\").stats, color = Colors.red }\n");
        write("game/enemies/bat.lua", "Data.enemy.bat = { hp = 3, stats = require(\"base\").stats }\n");
    }
    [[nodiscard]] std::string numbers() const {
        return eval(R"lua((function()
            local d, base = require("data"), require("base")
            local wolf, bat = d.enemy.wolf, d.enemy.bat
            return ("wolf %s %s, bat %s %s, base %s, bow %s"):format(wolf.hp, wolf.stats.hp, bat.hp, bat.stats.hp, base.stats.hp, d.weapon.bow.damage)
        end)())lua");
    }
    /// Saves a file again, with something in it that does not matter.
    void touch(const std::string& file) { write(file, readFileString(dir / file).value_or("") + "-- changed\n"); }
};
}  // namespace

TEST_F(LuaReloadTest, ChangesTheTableEverybodyHas) {
    write("config", "return { speed = 1, old = true, nested = { a = 1 } }");
    const auto config = lua_.require("config")->as<sol::table>();
    EXPECT_FALSE(eval("Held = require('config')").valid());

    EXPECT_EQ(change("config", "return { speed = 2, nested = { a = 5 } }"), Names{"config.lua"});
    EXPECT_EQ(config["speed"].get<int>(), 2);
    EXPECT_FALSE(config["old"].valid());
    EXPECT_EQ(eval<int>("Held.nested.a"), 5);
    EXPECT_TRUE(eval<bool>("Held == require('config')"));
}

TEST_F(LuaReloadTest, DoesNothingWhileNothingChanges) {
    write("config", "return {}");
    ASSERT_TRUE(lua_.require("config").has_value());
    Files::i().watch_->next = {};
    EXPECT_TRUE(lua_.reload(Files::i().takeChanged()).empty());
    Files::i().watch_->next = {};
    EXPECT_TRUE(lua_.reload(Files::i().takeChanged()).empty());
}

TEST_F(LuaReloadTest, RunsEveryModuleThatNeedsTheChangedOne) {
    write("base", "return { hp = 10 }");
    write("wolf", "local base = require('base')\nreturn { hp = base.hp * 2 }");
    write("pack", "local wolf = require('wolf')\nreturn { hp = wolf.hp * 3 }");
    write("other", "return count()");
    const auto pack = lua_.require("pack")->as<sol::table>();
    ASSERT_TRUE(lua_.require("other").has_value());

    EXPECT_EQ(change("base", "return { hp = 100 }"), (Names{"base.lua", "wolf.lua", "pack.lua"}));
    EXPECT_EQ(pack["hp"].get<int>(), 600);
    EXPECT_EQ(count_, 1);
}

TEST_F(LuaReloadTest, AMistakeKeepsTheOldVersion) {
    write("config", "return { speed = 1 }");
    write("user", "local c = require('config')\nreturn { twice = c.speed * 2 }");
    const auto user = lua_.require("user")->as<sol::table>();

    EXPECT_EQ(change("config", "return { speed = "), Names{"user.lua"});
    EXPECT_TRUE(takeError().starts_with("config.lua:1:"));
    EXPECT_EQ(user["twice"].get<int>(), 2);
    EXPECT_EQ(eval<int>("require('config').speed"), 1);

    EXPECT_EQ(change("config", "return { speed = 4 }"), (Names{"config.lua", "user.lua"}));
    EXPECT_TRUE(lua_.errors().empty());
    EXPECT_EQ(user["twice"].get<int>(), 8);
}

TEST_F(LuaReloadTest, AFixedFileRepairsWhatHasFailedBecauseOfIt) {
    write("base", "return nothing");
    write("main", "return { value = require('base').value }");
    EXPECT_FALSE(lua_.require("main").has_value());
    lua_.clearErrors();

    EXPECT_EQ(change("base", "return { value = 3 }"), (Names{"base.lua", "main.lua"}));
    EXPECT_EQ(eval<int>("require('main').value"), 3);
}

TEST_F(LuaReloadTest, FindsAFileThatWasMissing) {
    EXPECT_FALSE(lua_.require("later").has_value());
    lua_.clearErrors();
    EXPECT_EQ(change("later", "return 1"), Names{"later.lua"});
    EXPECT_TRUE(lua_.errors().empty());
}

TEST_F(LuaReloadTest, AnOptionalFileMayBeMissing) {
    write("main", "return { extra = try_require('extra') or 0 }");
    write("other", "return 1");
    const auto main = lua_.require("main")->as<sol::table>();
    ASSERT_TRUE(lua_.require("other").has_value());

    EXPECT_EQ(change("other", "return 2"), Names{"other.lua"});
    EXPECT_TRUE(lua_.errors().empty());
    EXPECT_EQ(change("extra", "return 5"), (Names{"extra.lua", "main.lua"}));
    EXPECT_EQ(main["extra"].get<int>(), 5);
}

TEST_F(LuaReloadTest, AFileThatIsStillMissingIsReportedAgain) {
    write("main", "\nrequire('typo')");
    write("other", "return 1");
    EXPECT_FALSE(lua_.require("main").has_value());
    EXPECT_FALSE(lua_.require("gone").has_value());
    ASSERT_TRUE(lua_.require("other").has_value());

    EXPECT_EQ(change("other", "return 2"), Names{"other.lua"});
    ASSERT_EQ(lua_.errors().size(), 2U);
    EXPECT_TRUE(lua_.errors()[0].starts_with("main.lua:2: there is no file \"typo.lua\"")) << lua_.errors()[0];
    EXPECT_TRUE(lua_.errors()[1].starts_with("there is no file \"gone.lua\"")) << lua_.errors()[1];
}

TEST_F(LuaReloadTest, FunctionsSeeTheTableThatStays) {
    const auto module = [](int version) {
        return fmt::format(R"(
            local M = {{ calls = 0, version = {} }}
            local function count() M.calls = M.calls + 1 end
            M.nested = {{ call = function() count() return M end }}
            function M.call() count() return M end
            return setmetatable(M, {{ __index = function() return M.version end }})
        )",
                           version);
    };
    write("m", module(1));
    EXPECT_FALSE(eval("Held = require('m')").valid());
    EXPECT_EQ(change("m", module(2)), Names{"m.lua"});
    EXPECT_TRUE(eval<bool>("Held.call() == Held"));
    EXPECT_TRUE(eval<bool>("Held.nested.call() == Held"));
    EXPECT_EQ(eval<int>("Held.calls"), 2);
    EXPECT_EQ(eval<int>("(function() Held.version = 7 return Held.anything end)()"), 7);
}

/// Everything that a file can do with its own table. Whoever holds the table has to see it, wherever it is.
TEST_F(LuaReloadTest, EverythingInsideSeesTheTableThatStays) {
    write("signal", "return { bind = function(object, name) return function(...) return object[name](object, ...) end end }");
    write("events", "return {}");
    const auto change_twice = [&](const std::string& code) {
        lua_.setGlobal("Held", sol::nil);
        write("m", code);
        std::ignore = lua_.reload({"m.lua"});
        EXPECT_TRUE(lua_.run("Held = require('m')").has_value());
        for (const auto* more : {" -- 1", " -- 2"}) {
            change("m", code + more);
            EXPECT_TRUE(lua_.errors().empty()) << lua_.errors()[0];
        }
    };
    change_twice("local M = { made = 0 } M.__index = M function M.new() M.made = M.made + 1 return setmetatable({}, M) end return M");
    EXPECT_EQ(eval<int>("Held.new().made"), 1) << "The way every class is written";
    change_twice("local M = { hp = 5 } M.__index = M M.first = setmetatable({}, M) return M");
    EXPECT_EQ(eval<int>("(function() Held.hp = 6 return Held.first.hp end)()"), 6) << "An object that was made at once";
    change_twice("local M = {} M.child = { parent = M } return M");
    EXPECT_TRUE(eval<bool>("Held.child.parent == Held"));
    change_twice("local M = { damage = 5 } M.fire = setmetatable({}, { __index = M }) return M");
    EXPECT_EQ(eval<int>("(function() Held.damage = 10 return Held.fire.damage end)()"), 10);
    change_twice("local M = { count = 0 } function M:add() self.count = self.count + 1 end M.on_click = require('signal').bind(M, 'add') return M");
    EXPECT_EQ(eval<int>("(function() Held.on_click() return Held.count end)()"), 1) << "A function of another module";
    change_twice("local M = { hits = 0 } require('events').on_hit = function() M.hits = M.hits + 1 end return M");
    EXPECT_EQ(eval<int>("(function() require('events').on_hit() return Held.hits end)()"), 1) << "In a table of another module";
    change_twice("local M = {} M.list = {} for i = 1, 3 do M.list[i] = { [M] = i } end return M");
    EXPECT_EQ(eval<int>("Held.list[2][Held]"), 2) << "As a key";
    change_twice("local M = { n = 5 } M.next = coroutine.wrap(function() local me = M while true do coroutine.yield(me.n) end end) M.next() return M");
    EXPECT_EQ(eval<int>("(function() Held.n = 6 return Held.next() end)()"), 6) << "In a local variable of a coroutine";
    change_twice("local M = { n = 5 } M.next = coroutine.wrap(function() while true do coroutine.yield(M.n) end end) return M");
    EXPECT_EQ(eval<int>("(function() Held.n = 6 return Held.next() end)()"), 6) << "In a coroutine that has not started";
    change_twice("local M = {} local t = M for i = 1, 20000 do t.next = { i = i, first = M } t = t.next end return M");
    EXPECT_TRUE(eval<bool>("Held.next.next.next.first == Held"));
}

/// They run before the reload is over.
TEST_F(LuaReloadTest, OtherFilesCallTheFunctionsOfANewVersion) {
    const std::string list = "local M = { count = 0 } function M.add() M.count = M.count + 1 end return M";
    write("list", list);
    write("a", "require('list').add() return {}");
    write("b", "require('list').add() return {}");
    ASSERT_TRUE(lua_.require("a").has_value() && lua_.require("b").has_value());
    for (const auto* more : {" -- 1", " -- 2"}) {
        EXPECT_EQ(change("list", list + more), (Names{"list.lua", "a.lua", "b.lua"}));
        EXPECT_EQ(eval<int>("require('list').count"), 2);
    }
}

/// Nobody needs it for a while, so nobody loads it again. But somebody still has its table.
TEST_F(LuaReloadTest, AModuleComesBackInACoroutine) {
    write("extra", "return { n = 1 }");
    write("main", "return { extra = require('extra') }");
    EXPECT_FALSE(eval("Held = require('main').extra").valid());
    change("main", "return {}");
    change("extra", "return { n = 2 }");
    EXPECT_EQ(eval<int>("Held.n"), 1);
    EXPECT_TRUE(eval<bool>("coroutine.wrap(function() return require('extra') == Held end)()"));
    EXPECT_EQ(eval<int>("Held.n"), 2);
    EXPECT_TRUE(lua_.errors().empty()) << lua_.errors()[0];
}

TEST_F(LuaReloadTest, EqualIsNotTheSame) {
    const std::string code =
        "local V = { __eq = function(a, b) return a.x == b.x end }\n"
        "return setmetatable({ x = 1, other = setmetatable({ x = 1, name = 'other' }, V) }, V)";
    write("m", code);
    EXPECT_FALSE(eval("Held = require('m')").valid());
    change("m", code + " -- 2");
    EXPECT_EQ(eval<std::string>("Held.other.name or 'gone'"), "other");
    change("m", "local V = { __eq = function(a, b) return a.missing.x end } return setmetatable({ a = 1, b = 2, other = setmetatable({}, V) }, V)");
    EXPECT_TRUE(lua_.errors().empty()) << lua_.errors()[0];
    EXPECT_TRUE(eval<bool>("Held.a == 1 and Held.b == 2"));
}

/// Whoever holds the first table gets the new content, whatever the files have returned in between.
TEST_F(LuaReloadTest, AModuleKeepsItsFirstTable) {
    write("config", "return { speed = 1 }");
    write("main", "return { speed = 0 }");
    const auto held = lua_.require("config")->as<sol::table>();
    int speed = 1;
    for (const auto* between : {"local config = { speed = 2 }", "return { speed = ", "return 5", "return require('main')", "return function() end"}) {
        change("config", between);
        lua_.clearErrors();
        change("config", fmt::format("return {{ speed = {} }}", ++speed));
        EXPECT_EQ(eval<int>("require('config').speed"), speed) << between;
        EXPECT_EQ(held["speed"].get<int>(), speed) << between;
        EXPECT_EQ(eval<int>("require('main').speed"), 0) << between;
    }
    // A module that passes on the table of another one
    write("first", "return require('config')");
    EXPECT_TRUE(eval<bool>("require('first') == require('config')"));
    EXPECT_EQ(change("config", "return { speed = 50 }"), (Names{"config.lua", "first.lua"}));
    EXPECT_TRUE(eval<bool>("require('first') == require('config')"));
    EXPECT_EQ(held["speed"].get<int>(), 50);
}

/// The new file is there, its users are changed, and the old one is gone.
TEST_F(LuaReloadTest, AModuleGetsAnotherName) {
    write("base", "return { hp = 1 }");
    write("bow", "return { hp = require('base').hp }");
    write("main", "return { hp = require('bow').hp }");
    ASSERT_TRUE(lua_.require("main").has_value());
    write("weapons/bow", "return { hp = require('base').hp }");
    std::filesystem::remove(dir_ / "game/bow.lua");
    change("main", "return { hp = require('weapons/bow').hp }");
    EXPECT_TRUE(lua_.errors().empty()) << lua_.errors()[0];
    for (int hp = 2; hp < 4; ++hp) {
        change("base", fmt::format("return {{ hp = {} }}", hp));
        EXPECT_TRUE(lua_.errors().empty()) << lua_.errors()[0];
        EXPECT_EQ(eval<int>("require('main').hp"), hp);
    }
}

TEST_F(LuaReloadTest, ABrokenFileThatNobodyUsesAnyMore) {
    write("experiment", "return { hp = nothing }");
    write("main", "return { hp = require('experiment').hp }");
    ASSERT_FALSE(lua_.require("main").has_value());
    change("main", "return { hp = 5 }");
    EXPECT_TRUE(lua_.errors().empty()) << lua_.errors()[0];
}

TEST_F(LuaReloadTest, AnOptionalFileIsDeleted) {
    write("base", "return { hp = 1 }");
    write("extra", "return { hp = require('base').hp }");
    write("main", "return { extra = try_require('extra') ~= nil }");
    EXPECT_TRUE(eval<bool>("require('main').extra"));
    std::filesystem::remove(dir_ / "game/extra.lua");
    change("base", "return { hp = 2 }");
    EXPECT_TRUE(lua_.errors().empty()) << lua_.errors()[0];
    EXPECT_FALSE(eval<bool>("require('main').extra"));
}

/// A forgotten "local" in front of a name that Lua has itself
TEST_F(LuaReloadTest, AForgottenLocalIsCorrected) {
    write("bow", "type = 'bow'\nreturn { type = type }");
    write("user", "return { is_table = type({}) == 'table' }");
    ASSERT_FALSE(lua_.require("bow").has_value());
    EXPECT_EQ(takeError(), "bow.lua:1: \"type\" is not a local variable, and files cannot change global ones");
    change("bow", "local type = 'bow'\nreturn { type = type }");
    EXPECT_TRUE(eval<bool>("require('user').is_table and require('bow').type == 'bow'"));
}

/// It has done half of its work when it fails.
TEST(LuaReload, APatchThatFailsHasNoEffect) {
    Zoo w;
    w.write("game/rules.lua",
            "local M = { gold = 1, prices = { bow = 5 } }\nlocal owner = \"rules\"\nfunction M.name() return owner end\n"
            "function M.rename(name) owner = name end\nreturn setmetatable(M, { __index = function(_, key) return \"no \" .. key end })\n");
    const std::string good =
        "local rules = require(\"rules\")\nrules.gold = 10\nrules.prices.bow = rules.prices.bow + 1\nrules.new = {}\n"
        "rules.rename(\"bob\")\nrequire(\"base\").stats.hp = 1\n";
    w.mod("alice", "data.patch.lua", "require(\"rules\").gold = 7\n");
    w.mod("bob", "data.patch.lua", good + "local x = nil + 1\n");
    w.start();
    const auto state = [&] {
        std::ignore = w.lua->require("data");
        return w.eval("(function() local r = require(\"rules\") return { r.gold, r.prices, r.name(), r.new, require(\"base\").stats.hp } end)()");
    };
    EXPECT_EQ(state(), "{ 7, { bow = 5 }, \"rules\", \"no new\", 100 }");
    EXPECT_TRUE(w.errors().contains("mods/bob/data.patch.lua:7: attempt to perform arithmetic on a nil value")) << w.errors();
    w.mod("bob", "data.patch.lua", good);
    w.update();
    EXPECT_EQ(state(), "{ 10, { bow = 6 }, \"bob\", {}, 1 }");
    w.mod("bob", "data.patch.lua", good + "local x = nil + 1\n");
    w.update();
    EXPECT_EQ(state(), "{ 7, { bow = 5 }, \"rules\", \"no new\", 100 }");
}

/// The patch of alice runs while the one of bob waits for the menu, and both change the rules.
TEST(LuaReload, APatchThatFailsTakesNothingFromOthers) {
    World w;
    w.write("game/main.lua", "require(\"start\")\nreturn { menu = require(\"ui/Menu\"), rules = require(\"rules\") }\n");
    w.write("game/start.lua", "return {}\n");
    w.write("game/rules.lua", "return { gold = 1, wood = 1 }\n");
    w.write("game/ui/Menu.lua", "return { hud = require(\"ui/Hud\") }\n");
    w.write("game/ui/Hud.lua", "return {}\n");
    w.mod("alice", "ui/Hud.patch.lua", "require(\"rules\").gold = 5\n");
    w.mod("bob", "start.patch.lua", "require(\"rules\").wood = 9\nrequire(\"ui/Menu\").title = \"Bob\"\nerror(\"no\")\n");
    w.start();
    std::ignore = w.lua->require("main");
    const auto main = [&] { return w.eval("require(\"main\")"); };
    EXPECT_EQ(main(), "{ menu = { hud = {} }, rules = { gold = 5, wood = 1 } }");
    for (const auto* file : {"start", "rules", "ui/Menu", "ui/Hud"}) {
        w.write(fmt::format("game/{}.lua", file), readFileString(w.dir / "game" / (std::string{file} + ".lua")).value_or("") + "-- changed\n");
        w.update();
        EXPECT_EQ(main(), "{ menu = { hud = {} }, rules = { gold = 5, wood = 1 } }") << file;
    }
}

/// The bow of bob needs the menu, and now the menu needs the bow. So nobody gets the menu, and nobody has to know that its icons are broken.
TEST(LuaReload, AModuleInACircleUsesNothing) {
    World w;
    const std::string menu = "return { icons = require(\"icons\") }\n";
    w.write("game/main.lua", "return { damage = require(\"bow\").damage }\n");
    w.write("game/bow.lua", "return { damage = 1 }\n");
    w.write("game/menu.lua", menu);
    w.write("game/icons.lua", "return {}\n");
    w.mod("bob", "bow.lua", "require(\"menu\")\nreturn { damage = 2 }\n");
    w.start();
    EXPECT_EQ(w.eval("require(\"main\").damage"), "2");
    w.write("game/menu.lua", "require(\"bow\")\n" + menu);
    w.write("game/icons.lua", "return { nothing.x }\n");
    w.update();
    EXPECT_EQ(w.eval("require(\"main\").damage"), "1");
    EXPECT_EQ(w.errors(), "menu.lua:1: a module requires itself: mods/bob/bow.lua -> menu.lua -> mods/bob/bow.lua\n");
    w.write("game/menu.lua", menu);
    w.write("game/icons.lua", "return { 5 }\n");
    w.update();
    EXPECT_EQ(w.eval("require(\"main\").damage .. require(\"menu\").icons[1]"), "\"25\"");
    EXPECT_EQ(w.errors(), "");
}

/// The hud goes on without the menu that needs it. It gets the menu as soon as that one does not need the hud any more.
TEST(LuaReload, ACircleIsGone) {
    World w;
    w.write("game/main.lua", "return { menu = require(\"menu\"), hud = require(\"hud\") }\n");
    w.write("game/menu.lua", "return { hud = require(\"hud\") }\n");
    w.write("game/hud.lua", "local has_menu = pcall(require, \"menu\")\nreturn { has_menu = has_menu }\n");
    w.start();
    EXPECT_EQ(w.eval("require(\"main\").hud"), "{ has_menu = false }");
    w.write("game/menu.lua", "return {}\n");
    w.update();
    EXPECT_EQ(w.eval("require(\"main\").hud"), "{ has_menu = true }");
}

/// The shop needs the menu, the menu asks for the hud, and the hud for the shop. Who has to go on without the other depends on who comes first.
TEST(LuaReload, SomebodyElseIsFirstInACircle) {
    World w;
    w.write("game/menu.lua", "return { has_hud = pcall(require, \"hud\") }\n");
    w.write("game/hud.lua", "return { has_shop = pcall(require, \"shop\") }\n");
    w.write("game/shop.lua", "require(\"menu\")\nreturn {}\n");
    const std::string menu_first = "local menu, hud = require(\"menu\"), require(\"hud\")\nrequire(\"shop\")\nreturn { menu, hud }\n";
    const std::string hud_first = "local hud, menu = require(\"hud\"), require(\"menu\")\nrequire(\"shop\")\nreturn { menu, hud }\n";
    w.write("game/main.lua", menu_first);
    w.start();
    EXPECT_EQ(w.eval("require(\"main\")"), "{ { has_hud = true }, { has_shop = false } }");
    w.write("game/main.lua", hud_first);
    w.update();
    EXPECT_EQ(w.eval("require(\"main\")"), "{ { has_hud = false }, { has_shop = true } }");
    w.write("game/main.lua", menu_first);
    w.update();
    EXPECT_EQ(w.eval("require(\"main\")"), "{ { has_hud = true }, { has_shop = false } }");
}

/// The menu brings the bow, and bob changes the rules in there. When it fails before that, the axe comes first and sees the rules of the game.
TEST(LuaReload, ACircleChangesTheOrderOfOthers) {
    World w;
    w.write("game/main.lua", "pcall(require, \"menu\")\nlocal damage = require(\"axe\").damage\nrequire(\"bow\")\nreturn damage\n");
    w.write("game/menu.lua", "return { require(\"bow\") }\n");
    w.write("game/axe.lua", "return { damage = require(\"rules\").damage }\n");
    w.write("game/bow.lua", "return {}\n");
    w.write("game/rules.lua", "return { damage = 1 }\n");
    w.mod("bob", "bow.patch.lua", "require(\"rules\").damage = 5\n");
    w.start();
    EXPECT_EQ(w.eval("require(\"main\")"), "5");
    w.write("game/menu.lua", "require(\"main\")\nreturn { require(\"bow\") }\n");
    w.update();
    EXPECT_EQ(w.eval("require(\"main\")"), "1");
}

/// The hud has asked for the menu in a circle, and only the patch of alice has got it. That one fails, so the menu changes no rules.
TEST(LuaReload, AModuleThatNobodyHasGot) {
    World w;
    w.write("game/main.lua", "require(\"hud\")\nrequire(\"shop\")\nreturn {}\n");
    w.write("game/rules.lua", "return { gold = 1 }\n");
    w.write("game/hud.lua", "pcall(require, \"menu\")\nreturn {}\n");
    w.write("game/menu.lua", "require(\"hud\")\nreturn {}\n");
    w.write("game/menu.patch.lua", "require(\"rules\").gold = 5\n");
    w.write("game/shop.lua", "return {}\n");
    w.write("game/shop.patch.lua", "require(\"rules\").gold = 2\n");
    w.mod("alice", "shop.patch.lua", "require(\"menu\")\nerror(\"no\")\n");
    w.start();
    std::ignore = w.lua->require("main");
    EXPECT_EQ(w.eval("require(\"rules\").gold"), "2");
    w.write("game/rules.lua", "return { gold = 1 }  -- changed\n");
    w.update();
    EXPECT_EQ(w.eval("require(\"rules\").gold"), "2");
}

/// The original runs too, to see what others use of it.
TEST(LuaReload, AFileThatReplacesAnotherHasTheLastWord) {
    World w;
    w.write("game/events.lua", "return {}\n");
    w.write("game/ui/Hud.lua", "require(\"events\").on_hit = function() return \"game\" end\nreturn {}\n");
    w.mod("bob", "ui/Hud.lua", "require(\"events\").on_hit = function() return \"bob\" end\nreturn {}\n");
    w.start();
    std::ignore = w.lua->require("ui/Hud");
    EXPECT_EQ(w.eval("require(\"events\").on_hit()"), "\"bob\"");
}

/// Its last value stays, and so does the line that is wrong in there.
TEST(LuaReload, NoFileOfAModuleWorksAnyMore) {
    struct Weapon {
        f32 damage = 1.0F;

        void read(lua::TableReader& r) { r.opt("damage", damage, {.min = 0}); }
    };
    using Weapons = std::map<std::string, std::map<std::string, Weapon>>;
    World w;
    w.write("game/data.lua", "return require_all(\"weapons\")\n");
    w.write("game/weapons/bow.lua", "Data.weapon.bow = {\n\tdamage = -1,\n}\n");
    w.start();
    std::ignore = lua::read<Weapons>(*w.lua->require("data"));
    EXPECT_EQ(w.errors(), "weapons/bow.lua:2: weapon.bow.damage: expected at least 0, got -1\n");
    w.write("game/weapons/bow.lua", "Data.weapon.bow = {\n\tdamage = -1,\n\n\tspeed = = 1\n}\n");
    w.update();
    std::ignore = lua::read<Weapons>(*w.lua->require("data"));
    EXPECT_EQ(w.errors(), "weapons/bow.lua:4: unexpected symbol near '='\nweapons/bow.lua:2: weapon.bow.damage: expected at least 0, got -1\n");
}

TEST_F(LuaReloadTest, LeavesTablesOfOtherModulesAlone) {
    write("a", "return { name = 'a' }");
    write("b", "return { name = 'b' }");
    write("pick", "return require('a')");
    ASSERT_TRUE(lua_.require("pick").has_value());
    EXPECT_EQ(change("pick", "return require('b')"), (Names{"b.lua", "pick.lua"}));
    EXPECT_EQ(eval<std::string>("require('a').name"), "a");
    EXPECT_EQ(eval<std::string>("require('pick').name"), "b");

    // And back: the content of a does not get into the table of b.
    EXPECT_EQ(change("pick", "return require('a')"), Names{"pick.lua"});
    EXPECT_EQ(eval<std::string>("require('b').name"), "b");
}

TEST_F(LuaReloadTest, SeesTheFirstFileOfAnEmptyFolder) {
    write("list", "local ok = pcall(require_all, 'skins')\nreturn { ok = ok }");
    EXPECT_FALSE(eval<bool>("require('list').ok"));
    lua_.reload(write("skins/red", "Data.skin.red = 1"));
    EXPECT_TRUE(eval<bool>("require('list').ok"));
}

TEST(LuaReload, ChangesOfModsNeverAddUp) {
    Zoo w;
    w.mod("bob", "enemies/wolf.patch.lua", "local wolf = Data.enemy.wolf\nwolf.hp = wolf.hp * 2\nwolf.stats.hp = wolf.stats.hp * 2\n");
    w.mod("carl", "data.patch.lua", "for _, enemy in pairs(Data.enemy) do\n\tenemy.hp = enemy.hp * 3\n\tenemy.stats.hp = enemy.stats.hp + 1\nend\n");
    w.start();
    const std::string right = "\"wolf 60 201, bat 9 101, base 100, bow 10\"";
    EXPECT_EQ(w.numbers(), right);
    for (const auto* file : {"weapons/bow.lua", "enemies/bat.lua", "enemies/wolf.lua", "base.lua", "data.lua"}) {
        w.touch(fmt::format("game/{}", file));
        w.update();
        EXPECT_EQ(w.numbers(), right) << file;
    }
    w.write("game/enemies/wolf.lua", "Data.enemy.wolf = { hp = 10, stats = \n");
    for (int i = 0; i < 3; ++i) {
        w.update();
        EXPECT_EQ(w.numbers(), right) << "Without a file that works, everything stays";
        EXPECT_EQ(w.errors(), "enemies/wolf.lua:2: unexpected symbol near '<eof>'\n");
        w.touch("game/weapons/bow.lua");
    }
    w.write("game/enemies/wolf.lua", "Data.enemy.wolf = { hp = 11, stats = require(\"base\").stats }\n");
    w.update();
    EXPECT_EQ(w.numbers(), "\"wolf 66 201, bat 9 101, base 100, bow 10\"");
    EXPECT_EQ(w.errors(), "");
}

TEST(LuaReload, FilesComeAndGo) {
    Zoo w;
    const auto club = [&] { return w.eval("require(\"data\").weapon.club"); };
    w.start();
    EXPECT_EQ(club(), "nil");
    w.write("game/weapons/club.lua", "Data.weapon.club = { damage = 4 }\n");
    w.update();
    EXPECT_EQ(w.loaded, (Names{"weapons/club.lua", "data.lua"}));
    EXPECT_EQ(club(), "{ damage = 4 }");
    std::filesystem::rename(w.dir / "game/weapons/club.lua", w.dir / "game/weapons/big_club.lua");
    w.update();
    EXPECT_EQ(club(), "{ damage = 4 }");
    EXPECT_EQ(w.errors(), "");
    w.remove("game/weapons/big_club.lua");
    w.update();
    EXPECT_EQ(club(), "nil");
    EXPECT_EQ(w.errors(), "");

    w.write("game/weapons/club.lua", "Data.weapon.bow = {}\n");
    const Log log;
    w.update();
    EXPECT_TRUE(w.errors().starts_with("weapons/club.lua:1: Data.weapon.bow is there already, from weapons/bow.lua")) << w.errors();
    EXPECT_FALSE(log.text().contains("big_club")) << "Nobody looks for the lines of a file that is gone. " << log.text();
}

/// Somebody has begun with a normal module, and wants to have things now.
TEST(LuaReload, AFileMayBeginToWriteIntoData) {
    Zoo w;
    w.write("game/weapons/club.lua", "return { damage = 4 }\n");
    w.start();
    EXPECT_EQ(w.eval("require(\"data\").weapon.club"), "nil");
    const auto message = "weapons/club.lua writes nothing into Data, and nobody requires it. Expected a line like Data.weapon.bow = { ... }\n";
    EXPECT_EQ(w.errors(), message);
    w.write("game/weapons/club.lua", "Data.weapon.club = { damage = 4 }\n");
    w.update();
    EXPECT_EQ(w.eval("require(\"data\").weapon.club"), "{ damage = 4 }");
    EXPECT_EQ(w.errors(), "");
    w.write("game/weapons/club.lua", "return { damage = 4 }\n");
    w.update();
    EXPECT_EQ(w.eval("require(\"data\").weapon.club"), "nil");
    EXPECT_EQ(w.errors(), message);
}

/// Somebody works on a mod while the game runs.
TEST(LuaReload, FilesOfAModComeAndGo) {
    Zoo w;
    w.mod("bob", "readme.txt", "");
    w.start();
    const auto damage = [&] {
        w.update();
        return w.eval("require(\"data\").weapon.bow.damage");
    };
    EXPECT_EQ(damage(), "10");
    w.mod("bob", "weapons/bow.patch.lua", "Data.weapon.bow.damage = 20\n");
    EXPECT_EQ(damage(), "20");
    w.mod("bob", "weapons/bow.patch.lua", "Data.weapon.bow.damage = 21\n");
    EXPECT_EQ(damage(), "21");
    w.mod("bob", "weapons/bow.patch.lua", "Data.weapon.bow.damage = \n");
    EXPECT_EQ(damage(), "10");
    EXPECT_EQ(w.errors(), "mods/bob/weapons/bow.patch.lua:2: unexpected symbol near '<eof>'\n");
    w.mod("bob", "weapons/bow.lua", "Data.weapon.bow = { damage = 50 }\n");
    w.remove("user/mods/bob/weapons/bow.patch.lua");
    EXPECT_EQ(damage(), "50");
    EXPECT_EQ(w.errors(), "");
    w.remove("user/mods/bob/weapons/bow.lua");
    EXPECT_EQ(damage(), "10");
    EXPECT_EQ(w.errors(), "");
}

/// Whoever has required it keeps the same table, whichever files it is made of.
TEST(LuaReload, AModuleKeepsItsTable) {
    Zoo w;
    const auto hud = [](int color, const std::string& title) {
        return fmt::format(
            "local Hud = {{ color = {} }}\nfunction Hud.title() return \"{} \" .. Hud.color end\nfunction Hud.draw() return Hud.title() end\nreturn Hud\n",
            color, title);
    };
    w.write("game/ui/Hud.lua", hud(1, "title"));
    w.write("game/ui/Menu.lua", "local Hud = require(\"ui/Hud\")\nreturn { draw = function() return Hud.draw() end }\n");
    w.mod("bob", "ui/Hud.patch.lua",
          "local Hud = require(\"ui/Hud\")\nlocal old = Hud.title\nfunction Hud.title() return old() .. \" by bob \" .. Hud.color end\n");
    w.start();
    EXPECT_EQ(w.eval("require(\"ui/Menu\").draw()"), "\"title 1 by bob 1\"");
    w.lua->setGlobal("Held", *w.lua->require("ui/Hud"));
    w.write("game/ui/Hud.lua", hud(23, "title"));
    w.update();
    EXPECT_EQ(w.eval("require(\"ui/Menu\").draw()"), "\"title 23 by bob 23\"");
    EXPECT_EQ(w.eval("(function() Held.color = 7 return Held.draw() end)()"), "\"title 7 by bob 7\"");
    w.mod("bob", "ui/Hud.lua", hud(5, "own title"));
    w.update();
    EXPECT_EQ(w.eval("require(\"ui/Menu\").draw() .. Held.color"), "\"own title 5 by bob 55\"");
    w.remove("user/mods/bob/ui/Hud.lua");
    w.update();
    EXPECT_EQ(w.eval("require(\"ui/Menu\").draw() .. Held.color"), "\"title 23 by bob 2323\"");
    EXPECT_EQ(w.eval("Held == require(\"ui/Hud\")"), "true");
    EXPECT_EQ(w.errors(), "");
}

TEST(LuaReload, SaysWhoHasRemovedAThing) {
    Zoo w;
    w.mod("bob", "enemies/wolf.patch.lua", "Data.enemy.wolf.color.r = 0.5\n");
    w.mod("carl", "enemies/bat.patch.lua", "Data.enemy.bat = nil\n");
    w.mod("carl", "enemies/wolf.lua", "Data.enemy.wolfs = { hp = 3 }\n");  // bob has done nothing wrong when this file has no wolf.
    w.mod("dora", "enemies/bat.patch.lua", "Data.enemy.bat.hp = 5\n");
    w.start();
    std::ignore = w.lua->require("data");
    EXPECT_EQ(
        w.errors(),
        "mods/dora/enemies/bat.patch.lua:1: attempt to index field 'bat' (a nil value) (it ran after mods/carl/enemies/bat.patch.lua)\n"
        "mods/carl/enemies/wolf.lua needs everything that enemies/wolf.lua has, but it has no enemy.wolf. To change only a part, write enemies/wolf.patch.lua\n"
        "mods/bob/enemies/wolf.patch.lua:1: r of Color(1, 0, 0, 1) cannot be changed, make a new one\n");
}

/// The functions of mle/utils.lua are in string, table and math, which nobody can change any more. So it only counts at a start.
TEST(LuaReload, FilesOfTheEngine) {
    Zoo w;
    w.write("game/mle/utils.patch.lua", "function math.half(x) return x / 2 end\n");
    w.write("game/mle/colors.patch.lua", "require(\"mle/colors\").gold = Color(1, 1, 0)\n");
    w.start();
    EXPECT_EQ(w.eval("math.half(10)") + w.eval("Colors.gold.r"), "51");
    w.write("game/mle/utils.patch.lua", "function math.half(x) return 0 end\n");
    w.write("game/mle/colors.patch.lua", "require(\"mle/colors\").gold = Color(0.5, 1, 0)\n");
    w.update();
    EXPECT_EQ(w.errors(), "");
    EXPECT_EQ(w.eval("math.half(10)") + w.eval("Colors.gold.r"), "50.5");

    w.write("game/mle/colors.patch.lua", "local Colors = require(\"mle/colors\")\nColors.red = Color(0, 1, 0)\nColors.silver = Color(\"#C0C0\")\n");
    w.update();
    EXPECT_EQ(w.errors(), "game/mle/colors.patch.lua:3: expected a color like \"#FF8800\" or a name from Colors, got \"#C0C0\"\n");
    EXPECT_EQ(w.eval("Color(\"red\")"), "Color(0, 1, 0, 1)") << "The game wins";
}

/// A patch may change more than its own module, and that must not add up.
TEST(LuaReload, AModChangesOtherModules) {
    Zoo w;
    w.write("game/rules.lua", "local M = { gold = 1, prices = { bow = 5 } }\nfunction M.pay(gold) M.gold = M.gold + gold end\nreturn M\n");
    w.write("game/ui/Hud.lua", "local Hud = {}\nfunction Hud.title() return \"hud\" end\nreturn Hud\n");
    w.write("game/ui/Menu.lua", "local Hud = require(\"ui/Hud\")\nreturn { title = function() return Hud.title() end }\n");
    w.mod("bob", "data.patch.lua",
          "local rules = require(\"rules\")\nrules.pay(1)\nrules.prices.bow = rules.prices.bow * 2\n"
          "local Hud = require(\"ui/Hud\")\nlocal old = Hud.title\nfunction Hud.title() return old() .. \" by bob\" end\nData.enemy.bat.hp = 4\n");
    w.start();
    std::ignore = w.lua->require("ui/Menu");
    std::ignore = w.lua->require("data");
    const auto state = [&] {
        return w.eval("require(\"ui/Menu\").title() .. require(\"rules\").gold .. require(\"rules\").prices.bow .. require(\"data\").enemy.bat.hp");
    };
    const std::string right = "\"hud by bob2104\"";
    EXPECT_EQ(state(), right);
    for (int i = 0; i < 3; ++i) {
        const auto changes = w.lua->history("data", {"enemy.bat.hp"})["enemy.bat.hp"];
        ASSERT_EQ(changes.size(), 2U);
        EXPECT_EQ(changes[1].file, "mods/bob/data.patch.lua");
    }
    EXPECT_EQ(state(), right) << "The history runs the files again, but nobody notices";
    for (const auto* file : {"weapons/bow", "rules", "ui/Hud", "ui/Menu", "data", "base"}) {
        w.touch(fmt::format("game/{}.lua", file));
        w.update();
        EXPECT_EQ(state(), right) << file;
        EXPECT_EQ(w.errors(), "");
    }
    w.remove("user/mods/bob/data.patch.lua");
    w.update();
    EXPECT_EQ(state(), "\"hud153\"");
}

/// At a start, the shop comes first because C++ asks for it first, then the bat, then a patch of the bat that changes the rules, and only the
/// wolf sees that. Live reload has to give everybody the same, although all of them have used the rules before.
TEST(LuaReload, APatchChangesWhatOthersHaveUsed) {
    World w;
    w.write("game/rules.lua", "return { gold = 1 }\n");
    w.write("game/shop.lua", "return { gold = require(\"rules\").gold }\n");
    w.write("game/data.lua", "return require_all(\"enemies\")\n");
    w.write("game/enemies/bat.lua", "Data.enemy.bat = { gold = require(\"rules\").gold }\n");
    w.write("game/enemies/wolf.lua", "Data.enemy.wolf = { gold = require(\"rules\").gold }\n");
    w.mod("bob", "readme.txt", "");
    const auto gold = [&] {  // Only the first require counts for the order.
        return w.eval("(function() local d, shop = require(\"data\"), require(\"shop\") return shop.gold .. d.enemy.bat.gold .. d.enemy.wolf.gold end)()");
    };
    w.start();
    std::ignore = w.lua->require("shop");
    std::ignore = w.lua->require("data");
    EXPECT_EQ(gold(), "\"111\"");
    w.mod("bob", "enemies/bat.patch.lua", "require(\"rules\").gold = 5\n");
    w.update();
    EXPECT_EQ(gold(), "\"115\"");
    EXPECT_EQ(w.loaded, (Names{"enemies/bat.lua", "data.lua", "rules.lua", "shop.lua", "enemies/wolf.lua"})) << "Each one only once";

    w.write("game/shop.lua", "return { gold = require(\"rules\").gold + 1 }\n");
    w.update();
    EXPECT_EQ(gold(), "\"215\"");
    w.write("game/enemies/ant.lua", "Data.enemy.ant = { gold = require(\"rules\").gold + 2 }\n");
    w.write("game/enemies/cat.lua", "Data.enemy.cat = { gold = require(\"rules\").gold + 2 }\n");
    w.update();
    EXPECT_EQ(w.eval("require(\"data\").enemy.ant.gold .. require(\"data\").enemy.cat.gold"), "\"37\"");
    w.remove("user/mods/bob/enemies/bat.patch.lua");
    w.update();
    EXPECT_EQ(gold(), "\"211\"");
    w.write("game/shop.lua", "return { gold = require(\"rules\").gold }\n");
    w.update();
    EXPECT_EQ(gold(), "\"111\"");
    EXPECT_EQ(w.loaded, Names{"shop.lua"}) << "Nobody changes the rules any more";
}

/// A patch of the menu changes the rules, so the shop sees that when it comes after the menu. Only main.lua says who comes first, and it does
/// not use the rules itself.
TEST(LuaReload, AFileChangesTheOrderOfOthers) {
    World w;
    w.write("game/rules.lua", "return { gold = 1 }\n");
    w.write("game/shop.lua", "return { gold = require(\"rules\").gold }\n");
    w.write("game/menu.lua", "return {}\n");
    w.mod("bob", "menu.patch.lua", "require(\"rules\").gold = 5\n");
    w.write("game/main.lua", "local shop = require(\"shop\")\nrequire(\"menu\")\nreturn shop\n");
    w.start();
    std::ignore = w.lua->require("main");
    const auto gold = [&] { return w.eval("require(\"main\").gold .. require(\"rules\").gold"); };
    EXPECT_EQ(gold(), "\"15\"");
    w.write("game/main.lua", "require(\"menu\")\nreturn require(\"shop\")\n");
    w.update();
    EXPECT_EQ(gold(), "\"55\"");
    w.write("game/main.lua", "return require(\"shop\")\n");
    w.update();
    EXPECT_EQ(gold(), "\"11\"") << "Nobody requires the menu any more";
}

/// Two names for one table
TEST(LuaReload, APatchChangesTheTableOfAnotherModule) {
    World w;
    w.write("game/rules.lua", "return { gold = 1 }\n");
    w.write("game/old_rules.lua", "return require(\"rules\")\n");
    w.write("game/main.lua", "return { rules = require(\"rules\"), old_rules = require(\"old_rules\") }\n");
    w.mod("bob", "readme.txt", "");
    w.start();
    std::ignore = w.lua->require("main");
    const auto gold = [&] { return w.eval("require(\"main\").rules.gold"); };
    for (const auto* patch : {"old_rules.patch.lua", "main.patch.lua"}) {
        for (const auto* code : {"r.gold = r.gold + 4\n", "r.gold = r.gold + 5\n"}) {
            w.mod("bob", patch, std::string{"local r = require(\"old_rules\")\n"} + code);
            w.update();
        }
        EXPECT_EQ(gold(), "6") << patch;
        w.mod("bob", patch, "require(\"old_rules\").gold = 7\nerror(\"no\")\n");
        w.update();
        EXPECT_EQ(gold(), "1") << patch;
        w.remove(fmt::format("user/mods/bob/{}", patch));
        w.update();
    }
}

/// Somebody saves another file, and the message is still on the screen. When the mistake is gone, the message is too.
TEST(LuaReload, AMessageStaysWhileItIsTrue) {
    struct Weapon {
        f32 damage = 1.0F;

        void read(lua::TableReader& r) { r.opt("damage", damage, {.min = 0}); }
    };
    struct GameData {
        std::map<std::string, Weapon> weapons;

        void read(lua::TableReader& r) {
            r.opt("weapon", weapons);
            r.allowOtherKeys();
        }
    };
    const auto check = [](const std::string& file, std::string_view wrong, const std::string& message) {
        Zoo w;
        w.write("game/ui/Hud.lua", "return {}\n");
        w.write("game/" + file, wrong);
        w.start();
        std::ignore = w.lua->require("ui/Hud");
        std::ignore = lua::read<GameData>(*w.lua->require("data"));
        EXPECT_EQ(w.errors(), message);

        const auto update = [&] {  // Like a game, which only reads the data again when it is new.
            w.update();
            if (std::ranges::contains(w.loaded, "data.lua")) {
                std::ignore = lua::read<GameData>(*w.lua->require("data"));
            }
        };
        w.touch("game/ui/Hud.lua");
        update();
        EXPECT_EQ(w.errors(), message);
        w.remove("game/" + file);
        update();
        EXPECT_EQ(w.errors(), "");
    };
    check("weapons/club.lua", "Data.weapon.club = \n", "weapons/club.lua:2: unexpected symbol near '<eof>'\n");
    check("weapons/club.lua", "Data.weapon.club = { damage = -1 }\n", "weapons/club.lua:1: weapon.club.damage: expected at least 0, got -1\n");
    check("weapons/club.lua", "Data.weapon.club = { damag = 5 }\n",
          "weapons/club.lua:1: weapon.club.damag: nothing reads this key, did you mean \"damage\"?\n");
    check("weapons/club.lua", "return 5\n",
          "weapons/club.lua writes nothing into Data, and nobody requires it. Expected a line like Data.weapon.bow = { ... }\n");
    check("weapons/club.lua", "Data.weapon.bow = {}\n",
          "weapons/club.lua:1: Data.weapon.bow is there already, from weapons/bow.lua. To change it, write weapons/bow.patch.lua\n");
    check("weapons/bow.patch.lua", "Data.weapon.bow.damage = -1\n",
          "weapons/bow.patch.lua is not used because of these mistakes\n"
          "weapons/bow.patch.lua:1: weapon.bow.damage: expected at least 0, got -1\n");
}

/// The picture of a new weapon often comes after the line that needs it.
TEST(LuaReload, APictureThatComesLater) {
    struct Weapon {
        FileName icon;
        f32 damage = 1.0F;

        void read(lua::TableReader& r) {
            r.opt("icon", icon);
            r.opt("damage", damage);
        }
    };
    struct Weapons {
        std::map<std::string, Weapon> weapons;

        void read(lua::TableReader& r) {
            r.opt("weapon", weapons);
            r.allowOtherKeys();
        }
    };
    Zoo w;
    w.write("game/weapons/club.lua", "Data.weapon.club = { icon = \"weapons/club.png\" }\n");
    w.mod("bob", "weapons/bow.patch.lua", "Data.weapon.bow.icon = \"weapons/bob_bow.png\"\nData.weapon.bow.damage = 12\n");
    w.start();
    const auto read = [&] { return lua::read<Weapons>(*w.lua->require("data")).value_or(Weapons{}).weapons; };
    EXPECT_EQ(read().at("bow").damage, 10);
    EXPECT_EQ(read().at("club").icon.text, "");
    EXPECT_EQ(w.errors(),
              "mods/bob/weapons/bow.patch.lua is not used because of these mistakes\n"
              "mods/bob/weapons/bow.patch.lua:1: weapon.bow.icon: there is no file \"weapons/bob_bow.png\"\n"
              "weapons/club.lua:1: weapon.club.icon: there is no file \"weapons/club.png\"\n");
    w.mod("bob", "weapons/bob_bow.png", "x");
    w.write("game/weapons/club.png", "x");
    w.update();
    EXPECT_TRUE(std::ranges::contains(w.loaded, "data.lua"));
    EXPECT_EQ(read().at("bow").damage, 12);
    EXPECT_EQ(read().at("club").icon.text, "weapons/club.png");
    EXPECT_EQ(w.errors(), "");
}

/// Somebody deletes a module, and then changes one that it has required.
TEST(LuaReload, AModuleThatIsGone) {
    Zoo w;
    w.write("game/ui/Old.lua", "return { base = require(\"base\") }\n");
    w.start();
    EXPECT_EQ(w.eval("require(\"ui/Old\").base.stats.hp"), "100");
    w.remove("game/ui/Old.lua");
    w.update();
    EXPECT_EQ(w.errors(), "") << "Nobody needs it, so nobody has to know";
    w.write("game/base.lua", "return { stats = { hp = 50 } }\n");
    w.update();
    EXPECT_EQ(w.numbers(), "\"wolf 10 50, bat 3 50, base 50, bow 10\"");
    EXPECT_EQ(w.eval("require(\"ui/Old\")"), "error");
    EXPECT_EQ(w.errors(), "console:1: there is no file \"ui/Old.lua\"\n");
}

/// C++ wants a module whose file is not there. The message stays until it is there.
TEST(LuaReload, AModuleThatIsNotThereYet) {
    Zoo w;
    w.start();
    EXPECT_FALSE(w.lua->require("ui/Settings").has_value());
    std::ignore = w.lua->require("data");
    w.touch("game/weapons/bow.lua");
    w.update();
    EXPECT_EQ(w.errors(), "there is no file \"ui/Settings.lua\"\n");
    w.write("game/ui/Settings.lua", "return {}\n");
    w.update();
    EXPECT_EQ(w.errors(), "");
}

TEST(LuaReload, SaysWhatHasRun) {
    Zoo w;
    w.start();
    std::ignore = w.lua->require("data");
    w.touch("game/weapons/bow.lua");
    {
        const Log log;
        w.update();
        EXPECT_TRUE(log.text().ends_with("Loaded again: weapons/bow.lua, data.lua\n")) << log.text();
    }
    w.write("game/icons/bow.png", "a picture");
    const Log log;
    w.update();
    EXPECT_EQ(log.text(), "");
}

/// lib/rules is only required through lib/shop. At a start, the axe comes before the patch for another weapon that changes the rules.
TEST(LuaReload, DoesNotSeeLaterPatchesThroughOthers) {
    World w;
    w.write("game/data.lua", "return require_all(\"weapons\")\n");
    w.write("game/lib/rules.lua", "return { damage = 10 }\n");
    w.write("game/lib/shop.lua", "return { rules = require(\"lib/rules\") }\n");
    w.write("game/weapons/axe.lua", "Data.weapon.axe = { damage = require(\"lib/shop\").rules.damage }\n");
    w.write("game/weapons/bow.lua", "Data.weapon.bow = {}\n");
    w.mod("bob", "weapons/bow.patch.lua", "require(\"lib/rules\").damage = 99\n");
    w.start();
    EXPECT_EQ(w.eval("require(\"data\").weapon.axe.damage"), "10");
    w.write("game/weapons/axe.lua", "Data.weapon.axe = { damage = require(\"lib/shop\").rules.damage, name = \"Axe\" }\n");
    w.update();
    EXPECT_EQ(w.eval("require(\"data\").weapon.axe"), "{ damage = 10, name = \"Axe\" }");
}

/// Files run again for it, and one of them loads something for the first time.
TEST(LuaReload, HistoryLeavesNothingBehind) {
    World w;
    w.write("game/data.lua", "return require_all(\"weapons\")\n");
    w.write("game/weapons/bow.lua", "Data.weapon.bow = { damage = 1 }\n");
    w.write("game/lib/bus.lua", "return { count = 0 }\n");
    w.write("game/lib/ice.lua", "return { bus = require(\"lib/bus\") }\n");
    w.mod("alice", "weapons/bow.lua", "require(\"lib/ice\")\nData.weapon.bow = { damage = 2 }\n");  // Only runs for the history.
    w.mod("bob", "weapons/bow.lua", "Data.weapon.bow = { damage = 3 }\n");
    w.mod("carl", "lib/ice.lua", "return { cold = true }\n");
    w.start();
    std::ignore = w.lua->require("data");
    EXPECT_EQ(w.lua->history("data", {"weapon.bow.damage"})["weapon.bow.damage"].size(), 3U);
    EXPECT_EQ(w.errors(), "");
    EXPECT_EQ(w.eval("require(\"lib/ice\").bus == require(\"lib/bus\")"), "true");
    EXPECT_EQ(w.errors(), "mods/carl/lib/ice.lua needs everything that lib/ice.lua has, but it has no bus. To change only a part, write lib/ice.patch.lua\n");
}

/// weapons/names.lua is a helper that only the UI needs, and the UI comes after the data.
TEST(LuaReload, SomebodyRequiresItLater) {
    World w;
    w.write("game/data.lua", "return require_all(\"weapons\")\n");
    w.write("game/weapons/bow.lua", "Data.weapon.bow = {}\n");
    w.write("game/weapons/names.lua", "return { bow = \"Bow\" }\n");
    w.write("game/ui/Hud.lua", "return { names = require(\"weapons/names\") }\n");
    w.start();
    std::ignore = w.lua->require("data");
    EXPECT_EQ(w.lua->errors().size(), 1U);
    std::ignore = w.lua->require("ui/Hud");
    EXPECT_EQ(w.errors(), "");
    w.write("game/weapons/bow.lua", "Data.weapon.bow = { damage = 2 }\n");
    w.update();
    EXPECT_EQ(w.errors(), "");
}
