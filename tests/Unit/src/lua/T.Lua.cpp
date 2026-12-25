#include <algorithm>
#include <map>
#include <thread>

#include "LuaTest.h"
#include "World.h"
#include "mle/core/Logger.h"
#include "mle/lua/TableReader.h"

namespace {
/// Knows how many of its objects there are.
struct Counted {
    static inline int count_ = 0;

    Counted() { ++count_; }
    Counted(const Counted& /*other*/) { ++count_; }
    Counted& operator=(const Counted&) = default;
    ~Counted() { --count_; }
};
}  // namespace

TEST_F(LuaTest, RunsAModuleOnce) {
    write("counter", "return { runs = count() }");
    write("main", "return require('counter')");
    const auto a_r = lua_.require("counter");
    const auto b_r = lua_.require("main");
    ASSERT_TRUE(a_r && b_r);
    EXPECT_EQ(a_r->pointer(), b_r->pointer());
    EXPECT_EQ(count_, 1);
}

TEST_F(LuaTest, AModuleHasToReturnSomething) {
    write("setup", "count()");
    EXPECT_FALSE(lua_.require("setup").has_value());
    EXPECT_FALSE(lua_.require("setup").has_value());
    EXPECT_EQ(count_, 1);
    EXPECT_EQ(takeError(), "setup.lua neither returns something nor writes into Data. Is the return at its end missing?");
}

TEST_F(LuaTest, TellsWhichFileIsMissing) {
    write("main", "\nrequire('typo')");
    EXPECT_EQ(lua_.require("nothing").error(), Result::NOT_FOUND);
    EXPECT_EQ(takeError(), "there is no file \"nothing.lua\"");
    EXPECT_EQ(lua_.require("main").error(), Result::LUA_ERROR);
    EXPECT_EQ(takeError(), "main.lua:2: there is no file \"typo.lua\"");
    EXPECT_FALSE(lua_.run("require_all('nowhere')").has_value());
    EXPECT_EQ(takeError(), "console:1: there are no Lua files in the folder \"nowhere\"");
}

TEST_F(LuaTest, TryRequireOnlyForgivesAMissingFile) {
    write("broken", "return 1 +");
    write("needy", "return require('nothing')");
    write("fine", "return 5");
    EXPECT_FALSE(eval("try_require('nothing')").valid());
    EXPECT_EQ(eval<int>("try_require('fine')"), 5);
    EXPECT_FALSE(lua_.run("try_require('broken')").has_value());
    EXPECT_FALSE(lua_.run("try_require('needy')").has_value());
}

TEST_F(LuaTest, ModuleNamesCannotLeaveTheFolder) {
    std::ofstream{dir_.path().parent_path() / "outside.lua"} << "return 1";
    for (const auto* name : {"../outside", "ui/../../outside", "/etc/passwd", "C:/x", "ui\\main", "main.lua", "ui.main", "", "ui//main", "ui/", "ui/main "}) {
        EXPECT_EQ(lua_.require(name).error(), Result::INVALID_ARGUMENT) << name;
        EXPECT_EQ(takeError(), fmt::format("\"{}\" cannot be a module, their names look like \"ui/Menu\"", name));
    }
    std::filesystem::remove(dir_.path().parent_path() / "outside.lua");
}

TEST_F(LuaTest, AnErrorHasFileLineAndStack) {
    write("util", "local M = {}\nfunction M.crash(t)\n  return t.a.b\nend\nreturn M");
    write("main", "local util = require('util')\n\nlocal x = util.crash({})\nreturn x");
    EXPECT_EQ(lua_.require("main").error(), Result::LUA_ERROR);
    ASSERT_EQ(lua_.errors().size(), 1U);
    const auto& text = lua_.errors()[0];
    EXPECT_TRUE(text.starts_with("util.lua:3: attempt to index field 'a'")) << text;
    EXPECT_TRUE(text.contains("main.lua:3: in main chunk")) << text;
}

TEST_F(LuaTest, AnErrorInANestedModuleKeepsItsOwnStack) {
    write("a", "return require('b')");
    write("b", "return require('c')");
    write("c", "local function f()\n  error('deep')\nend\nf()\nreturn 1");
    EXPECT_FALSE(lua_.require("a").has_value());
    ASSERT_EQ(lua_.errors().size(), 1U);
    const auto& text = lua_.errors()[0];
    EXPECT_TRUE(text.starts_with("c.lua:2: deep\nstack traceback:")) << text;
    EXPECT_TRUE(text.contains("c.lua:4")) << text;
    EXPECT_EQ(text.find("stack traceback:"), text.rfind("stack traceback:")) << text;
}

TEST_F(LuaTest, ShowsWhereAFileIsNotValid) {
    const auto error_of = [&](std::string_view code) {
        write("main", code);
        std::ignore = lua_.reload({"main.lua"});
        EXPECT_FALSE(lua_.require("main").has_value());
        return takeError();
    };
    EXPECT_EQ(error_of("local t = {\n  a = 1\n  b = 2\n}"),
              "main.lua:3: '}' expected (to close '{' at line 1) near 'b', is there a comma missing in front of it?");
    EXPECT_EQ(error_of("return { fire-staff = 1 }"), "main.lua:1: '}' expected near '=', such a key needs brackets: [\"a-b\"] = 1");
    EXPECT_EQ(error_of("return { a = 1"), "main.lua:1: '}' expected near '<eof>'");
    EXPECT_EQ(error_of("local x = = 5"), "main.lua:1: unexpected symbol near '='");
}

/// LuaJIT forgets a function that ends with "return other()".
TEST_F(LuaTest, AFileThatEndsWithACallIsNotMistakenForAnother) {
    write("missing", "return require('typo')");
    write("wrong", "return Vec2f('a', 1)");
    write("folder", "return require_all('nowhere')");
    const std::map<std::string, std::string> messages{
        {"missing", "missing.lua: there is no file \"typo.lua\""},
        {"wrong", "wrong.lua: wrong arguments for this function: (\"a\", 1)"},
        {"folder", "folder.lua: there are no Lua files in the folder \"nowhere\""},
    };
    for (const auto& [name, message] : messages) {
        write("needs_" + name, fmt::format("local a = 1\nlocal b = require('{}')\nreturn b", name));
        EXPECT_FALSE(lua_.require("needs_" + name).has_value());
        EXPECT_EQ(takeError(), message);
        EXPECT_FALSE(lua_.require(name).has_value());
        EXPECT_EQ(takeError(), message);
    }
}

/// Lua takes the last one without a word.
TEST_F(LuaTest, TellsAboutAKeyThatIsInATableTwice) {
    write("weapons", "return {\n  bow = { hp = 1 },\n  sword = { hp = 1 },\n  bow = { hp = 2 },\n}");
    ASSERT_TRUE(lua_.require("weapons").has_value());
    EXPECT_EQ(takeError(), "weapons.lua:4: bow is in line 2 too, only the last one counts");
    write("other", "return 1");
    std::ignore = lua_.reload(write("other", "return 2"));
    EXPECT_EQ(takeError(), "weapons.lua:4: bow is in line 2 too, only the last one counts") << "It is still true";
    std::ignore = lua_.reload(write("weapons", "return {\n  bow = { hp = 1 },\n}"));
    EXPECT_TRUE(lua_.errors().empty());
}

TEST_F(LuaTest, NoticesModulesThatNeedEachOther) {
    write("a", "return require('b')");
    write("b", "return require('a')");
    EXPECT_EQ(lua_.require("a").error(), Result::LUA_ERROR);
    EXPECT_EQ(takeError(), "b.lua: a module requires itself: a.lua -> b.lua -> a.lua");
}

TEST_F(LuaTest, TriesAFailedModuleAgain) {
    write("main", "error('not yet')");
    EXPECT_FALSE(lua_.require("main").has_value());
    EXPECT_EQ(lua_.reload(write("main", "return 7")), std::vector<std::string>{"main.lua"});
    const auto value_r = lua_.require("main");
    ASSERT_TRUE(value_r.has_value());
    EXPECT_EQ(value_r->as<int>(), 7);
}

TEST_F(LuaTest, UnknownGlobalsAreErrors) {
    lua_.setGlobal("health", 5);
    write("read", "\nreturn heatlh");
    EXPECT_FALSE(lua_.require("read").has_value());
    EXPECT_EQ(takeError(), "read.lua:2: there is no global \"heatlh\", did you mean \"health\"?");
    EXPECT_FALSE(lua_.sol_["heatlh"].valid()) << "C++ may ask for any name";
    write("write", "local function f()\n  speed = 1\nend\nf()\nreturn 1");
    EXPECT_FALSE(lua_.require("write").has_value());
    EXPECT_EQ(takeError(), "write.lua:2: \"speed\" is not a local variable, and files cannot change global ones");
    EXPECT_FALSE(lua_.getGlobal("speed").valid());
    // One mod cannot take it away from the others.
    write("change", "health = 6\nreturn 1");
    EXPECT_FALSE(lua_.require("change").has_value());
    EXPECT_EQ(takeError(), "change.lua:1: \"health\" is not a local variable, and files cannot change global ones");
    EXPECT_EQ(eval<int>("health"), 5);
}

TEST_F(LuaTest, ScriptsHaveNoAccessToTheSystem) {
    for (const auto* name : {"io", "os", "package", "debug", "ffi", "jit", "_G", "dofile", "loadfile", "load", "loadstring", "module", "getfenv", "setfenv",
                             "newproxy", "collectgarbage", "gcinfo"}) {
        EXPECT_FALSE(lua_.getGlobal(name).valid()) << name;
    }
    write("bytecode", eval<std::string>("string.dump(function() return 5 end)"));
    EXPECT_EQ(lua_.require("bytecode").error_or(Result::OK), Result::LUA_ERROR);
    EXPECT_EQ(takeError(), "bytecode.lua: attempt to load a binary chunk (mode is 't')");
}

/// The functions in a metatable trust their arguments, so scripts get none.
TEST_F(LuaTest, ScriptsHaveNoAccessToTheMetatablesOfTheEngine) {
    for (const auto* value : {"Vec2f(1, 2)", "Vec2f", "Color(1, 0, 0)", "Stopwatch()", "''", "string", "table", "math", "bit", "coroutine"}) {
        EXPECT_EQ(lua::toString(eval(fmt::format("getmetatable({})", value))), "false") << value;
    }
    for (const auto* code :
         {"setmetatable(string, {})", "string.x = 5", "coroutine.x = 5", "Vec2f.__gc = print", "Vec2f(1, 2).__gc()", "Vec2f.x = 5", "Vec2f.__type.name = 5"}) {
        EXPECT_FALSE(lua_.run(code).has_value()) << code;
        lua_.clearErrors();
    }
}

TEST_F(LuaTest, EveryStartHasOtherRandomNumbers) {
    Lua other;
    other.init();
    EXPECT_NE(eval<f64>("math.random()"), lua::to<f64>(*other.run("math.random()")).value_or(0.0));
}

#ifdef MLE_IS_DEBUG_BUILD
TEST_F(LuaTest, OnlyOneThreadMayUseIt) {
    EXPECT_DEATH(std::thread{[&] { std::ignore = lua_.require("any"); }}.join(), "Lua is used by the thread");
}
#endif

TEST_F(LuaTest, PrintsToTheLogWithThePlaceInTheScript) {
    const ServiceScope<Logger> logger{dir_.path()};
    write("main", "\nprint('hello', 12, { b = 2, a = { 1, 'x' } })\nlog.warn('careful')\nreturn true");
    EXPECT_TRUE(lua_.require("main").has_value());
    const auto text = readFileString(dir_ / "latest.log").value_or("");
    EXPECT_TRUE(text.contains("[main.lua:2]")) << text;
    EXPECT_TRUE(text.contains(R"(hello 12 { a = { 1, "x" }, b = 2 })")) << text;
    EXPECT_TRUE(text.contains("[main.lua:3]")) << text;
    EXPECT_TRUE(text.contains("careful")) << text;
}

/// The code is put into brackets, but a mistake is in the line that somebody has typed.
TEST_F(LuaTest, OneLineHasNoSecondOne) {
    for (const auto* code : {"weapons", "nothing.x", "string.rep()"}) {
        EXPECT_FALSE(lua_.run(code).has_value());
        EXPECT_TRUE(takeError().starts_with("console:1: ")) << code;
    }
    EXPECT_EQ(eval<int>("1 + 2 -- three"), 3);
}

TEST_F(LuaTest, TheSameErrorIsReportedOnce) {
    const ServiceScope<Logger> logger{dir_.path()};
    for (int i = 0; i < 100; ++i) {
        EXPECT_FALSE(lua_.run("error('again')").has_value());
    }
    EXPECT_TRUE(takeError().ends_with("again"));
    const auto text = readFileString(dir_ / "latest.log").value_or("");
    EXPECT_EQ(text.find("again"), text.rfind("again"));

    // Three files fail because of the same one.
    write("util", "return 1 +");
    for (const auto* name : {"a", "b", "c"}) {
        write(name, "local util = require('util') return util");
        EXPECT_FALSE(lua_.require(name).has_value());
    }
    EXPECT_EQ(takeError(), "util.lua:1: unexpected symbol near '<eof>'");
}

TEST_F(LuaTest, ManyDifferentErrorsDoNotFloodTheList) {
    const ServiceScope<Logger> logger{dir_.path()};
    EXPECT_FALSE(lua_.run("error('the cause')").has_value());
    for (int i = 0; i < 1000; ++i) {
        EXPECT_FALSE(lua_.run(fmt::format("error('number {}')", i)).has_value());
    }
    EXPECT_LE(lua_.errors().size(), 20U);
    EXPECT_TRUE(lua_.errors().front().contains("the cause"));
    const auto text = readFileString(dir_ / "latest.log").value_or("");
    EXPECT_TRUE(text.contains("One of more than 16 mistakes: console:1: number 15")) << text;
}

/// An optional file that is not there is nothing that anybody has to know.
TEST_F(LuaTest, AMessageDoesNotAskForFilesThatNobodyNeeds) {
    const ServiceScope<Logger> logger{dir_.path()};
    EXPECT_FALSE(eval("try_require('colors')").valid());
    write("weapons", "return { bow = { damage = 5 } }");
    EXPECT_TRUE(lua_.require("weapons").has_value());
    EXPECT_EQ(lua_.whereIs("bow.damage", "weapons.lua"), "weapons.lua:1");
    const auto text = readFileString(dir_ / "latest.log").value_or("");
    EXPECT_FALSE(text.contains("colors")) << text;
}

TEST_F(LuaTest, KnowsTheOrderOfKeysInAllFilesOfAModule) {
    write("weapons", "return { sword = 1, bow = 2, axe = 3 }");
    write("weapons.patch", "local weapons = require('weapons')\nweapons.dagger = 4\nweapons.club = 5\nweapons.bow = 6");
    EXPECT_FALSE(lua_.placeOf("bow", "weapons").has_value()) << "It has not run yet";
    EXPECT_TRUE(lua_.require("weapons").has_value());
    std::vector<std::string> names{"axe", "bow", "club", "dagger", "sword"};
    std::ranges::sort(names, {}, [&](const auto& name) { return lua_.placeOf(name, "weapons").value_or(0); });
    EXPECT_EQ(names, (std::vector<std::string>{"sword", "bow", "axe", "dagger", "club"}));
    EXPECT_FALSE(lua_.placeOf("spear", "weapons").has_value());
}

TEST_F(LuaTest, RunTakesExpressionsAndStatements) {
    EXPECT_EQ(eval<int>("1 + 2"), 3);
    EXPECT_FALSE(eval("Answer = 42").valid());
    EXPECT_EQ(eval<int>("return Answer"), 42);
    EXPECT_EQ(eval<int>("1 + 2 -- three"), 3);
    EXPECT_FALSE(lua_.run("1 +").has_value());
}

TEST_F(LuaTest, AnErrorThatIsNoTextHasAPlaceToo) {
    write("main", "\nerror({})");
    EXPECT_FALSE(lua_.require("main").has_value());
    EXPECT_EQ(takeError(), "main.lua:2: error with a table instead of a text");
    EXPECT_FALSE(lua_.run("error()").has_value());
    EXPECT_EQ(takeError(), "console:1: error with nil instead of a text");
    EXPECT_FALSE(lua_.run("error(setmetatable({}, { __tostring = function() return 'my own text' end }))").has_value());
    EXPECT_EQ(takeError(), "console:1: my own text");
}

/// A mistake while another one is handled. LuaJIT only says "error in error handling" then, or never stops.
TEST_F(LuaTest, AnErrorInsideOfAnErrorHandler) {
    EXPECT_FALSE(lua_.run("error(setmetatable({}, { __tostring = function() error('inner') end }))").has_value());
    EXPECT_EQ(takeError(), "console:1: inner");
    for (const auto* handler :
         {"pcall(error) return Vec2f(1, 2).foo", "pcall(error) return Color()", "pcall(error) return require('none')", "error('inner')"}) {
        const auto code = fmt::format("(function() local _, text = xpcall(function() error('x') end, function() {} end) return tostring(text) end)()", handler);
        EXPECT_FALSE(eval<std::string>(code).empty()) << code;
    }
    EXPECT_EQ(eval<std::string>("select(2, xpcall(function() error('x') end, function() error('inner') end))"), "console:1: inner");
    EXPECT_EQ(eval<std::string>("select(2, xpcall(function() error('x', 0) end, function(text) return text .. '!' end))"), "x!");
    EXPECT_EQ(eval<int>("select(2, xpcall(function(...) return select('#', ...) end, print, 1, 2, 3))"), 3);
}

TEST_F(LuaTest, KnowsTheFileThatIsLoading) {
    std::string seen;
    lua_.setGlobal("look", [&] {
        const auto loading = lua_.loading();
        seen += loading ? fmt::format("{} {} {}\n", loading->module, loading->file, loading->is_patch) : "nothing\n";
    });
    write("inner", "look() return 1");
    write("main", "require('inner') look() return {}");
    write("main.patch", "look()");
    ASSERT_TRUE(lua_.require("main").has_value());
    ASSERT_TRUE(lua_.run("look()").has_value());
    EXPECT_EQ(seen, "inner inner.lua false\nmain main.lua false\nmain main.patch.lua true\nnothing\n");
}

TEST_F(LuaTest, KnowsWhereAFunctionHasWrittenAKey) {
    write("parts", "return {\n  { height = 5 },\n}");
    write("main", R"(local parts = require("parts")
local before = { width = 1, height = 2 }
return function()
    return { width = 3, color = "red" }
end)");
    const auto make = eval("require('main')");
    const auto where = [&](const std::string& table, const std::string& key) { return lua_.whereIs(eval(table).as<sol::table>(), key, {make}); };
    EXPECT_EQ(where("{ width = 3 }", "width"), "main.lua:4");
    EXPECT_EQ(where("{ width = 3, height = 2 }", "height"), "main.lua:2");
    EXPECT_EQ(where("{ radius = 3 }", "radius"), "main.lua:3");  // Nowhere, so it is where the function begins.
    write("main", "local parts = require('parts')\nreturn function() return parts[1] end");
    lua_.reload({"main.lua"});
    EXPECT_EQ(lua_.whereIs(eval("{ height = 5 }").as<sol::table>(), "height", {eval("require('main')")}), "parts.lua:2");

    // Both write a color, but the names fit to that in the second one.
    write("inner", "return function(o)\n    return { color = o.color, border = 2, radius = 3 }\nend");
    write("outer", "return function()\n    return { color = 'rde', width = 3 }\nend");
    EXPECT_EQ(lua_.whereIs(eval("{ color = 'rde', width = 3 }").as<sol::table>(), "color", {eval("require('inner')"), eval("require('outer')")}),
              "outer.lua:2");
}

TEST_F(LuaTest, SurvivesEndlessRecursion) {
    write("main", "local function f() return 1 + f() end\nreturn f()");
    EXPECT_FALSE(lua_.require("main").has_value());
    EXPECT_TRUE(takeError().contains("stack overflow"));
    EXPECT_FALSE(lua_.run("local function f() return 1 + f() end f()").has_value());
    EXPECT_TRUE(takeError().contains("stack overflow"));

    // LuaJIT only looks after its own stack, and all of these use the one of the program.
    lua_.setGlobal("call", [](const sol::object& function) { std::ignore = lua::Fn{function}.call(); });
    for (const auto* code : {
             "local function f(s) return (s:gsub('.', f)) end f('x')",
             "local function f() return ('%s'):format(setmetatable({}, { __tostring = f })) end f()",
             "local function f() return coroutine.wrap(f)() end f()",
             "local function f() local x = coroutine.wrap(f)() return x end f()",
             "local function f() return assert(coroutine.resume(coroutine.create(f))) end f()",
             "local function f() table.sort({ 1, 2, 3 }, f) end f()",
             "local function f() return call(f) end f()",
             "local t = setmetatable({}, {}) getmetatable(t).__index = function(_, key) return ('x'):gsub('.', function() return t[key] end) end local x = t.a",
         }) {
        std::ignore = lua_.run(code);
        ASSERT_FALSE(lua_.errors().empty()) << code;
        EXPECT_TRUE(lua_.errors().back().contains("stack overflow")) << code << ": " << lua_.errors().back();
        EXPECT_LT(lua_.errors().back().find('\n'), 100U) << code;
        lua_.clearErrors();
        EXPECT_EQ(eval<int>("1"), 1) << code;
    }
}

/// Lua collects its garbage at any time, also when it cannot call anything else any more.
TEST_F(LuaTest, DestroysObjectsAtTheEndOfTheStack) {
    lua_.newUsertype<Counted>("Counted", sol::call_constructor, sol::constructors<Counted()>());
    EXPECT_FALSE(lua_.run("local function f() for i = 1, 20 do local c = Counted() end return f() + 1 end f()").has_value());
    EXPECT_TRUE(takeError().contains("stack overflow"));
    lua_gc(lua_.sol_.lua_state(), LUA_GCCOLLECT, 0);
    EXPECT_EQ(Counted::count_, 0);
}

/// Calls from Lua to C++ where the stack of Lua is nearly full. How much is left is different for every size of the function.
TEST_F(LuaTest, SurvivesCallsAtTheEndOfTheStack) {
    struct Enemy {
        f32 hp = 1.0F;
        vec2f pos{};
        std::vector<Enemy> children;

        void read(lua::TableReader& r) {
            r.opt("hp", hp);
            r.opt("pos", pos);
            r.opt("children", children);
        }
    };
    lua_.setGlobal("read", [](const sol::object& table) { return lua::read<Enemy>(table, "enemy").has_value(); });
    lua_.setGlobal("text", [](const sol::object& value) { return lua::toString(value); });
    for (const auto* call :
         {"read({ hp = 1, pos = { 1, 2 }, children = { { children = { {} } } } })", "text({ { { 1 } } })", "local x = Color('red')",
          "local x = Vec2f(1, 2) + Vec2f(3, 4)", "Vec2f(1, 2):length()", "local x = Vec2f(1, 2).lenght", "Color.from_hsv('x')", "require('mle/utils')"}) {
        for (int locals = 0; locals < 20; ++locals) {
            std::string names = "local a";
            for (int i = 0; i < locals; ++i) {
                names += fmt::format(", a{}", i);
            }
            // The first time it only looks how deep it can go. The second time it makes the call in the last ones.
            const auto code = fmt::format(R"(
                local deepest, from = 0, math.huge
                local function f(n)
                    {}
                    if n > from then
                        {}
                    end
                    deepest = n
                    return f(n + 1) + 1
                end
                pcall(f, 1)
                from = deepest - 60
                local ok, text = pcall(f, 1)
                return not ok and type(text) == "string" and deepest > 1000)",
                                          names, call);
            EXPECT_TRUE(eval<bool>(code)) << code;
            lua_.clearErrors();
        }
    }
    // Nearly as many arguments as a C++ function can get
    EXPECT_FALSE(
        eval<std::string>("(function() local t = {} for i = 1, 7990 do t[i] = i end return select(2, pcall(text, { { 1 } }, unpack(t))) end)()").empty());
}

TEST_F(LuaTest, StatesDoNotShareAnything) {
    Lua other;
    other.init();
    EXPECT_FALSE(eval("Mine = 1").valid());
    EXPECT_FALSE(other.getGlobal("Mine").valid());
    EXPECT_EQ(&Lua::of(other.createTable().lua_state()), &other);
    EXPECT_EQ(&Lua::of(lua_.createTable().lua_state()), &lua_);
}

TEST_F(LuaTest, FreesMemoryInSmallSteps) {
    // 20 MB that nobody uses.
    EXPECT_TRUE(lua_.run("local t = {} for i = 1, 200000 do t[i] = { i } end").has_value());
    lua_.collectGarbage(0us);
    const usize before = lua_.heapSize();
    usize calls = 1;
    while (lua_.heapSize() > before / 4 && calls < 1'000'000) {
        // LuaJIT may have begun a collection while the garbage was made. That one does not free it, but the next one does.
        lua_.next_collection_ = lua_.collecting_ ? lua_.next_collection_ : 0;
        lua_.collectGarbage(0us);
        ++calls;
    }
    EXPECT_LT(lua_.heapSize(), before / 2);
    EXPECT_GT(calls, 100U);  // Not everything at once

    // When it is done, it waits until there is new garbage.
    while (lua_.collecting_) {
        lua_.collectGarbage(0us);
    }
    const usize after = lua_.heapSize();
    lua_.collectGarbage(1h);
    EXPECT_FALSE(lua_.collecting_);
    EXPECT_EQ(lua_.heapSize(), after);
}

TEST_F(LuaTest, KeepsUpWithScriptsThatMakeMuchGarbage) {
    const lua::Fn make{eval("function() local t = {} for i = 1, 5000 do t[i % 10] = { i } end end")};
    usize largest = 0;
    for (int i = 0; i < 200; ++i) {
        ASSERT_TRUE(make.call().has_value());
        lua_.collectGarbage(0us);
        largest = std::max(largest, lua_.heapSize());
    }
    EXPECT_LT(largest, 8U << 20U) << "It makes about 100 MB";
}

/// So an update never takes longer because of the garbage of others.
TEST_F(LuaTest, WithEnoughTimeNothingIsFreedWhileAScriptRuns) {
    ASSERT_TRUE(lua_.run("Keep = {} for i = 1, 50000 do Keep[i] = { i } end").has_value());
    lua_.collectGarbage(1h);
    const lua::Fn make{eval("function() local t = {} for i = 1, 2000 do t[i] = { i } end end")};
    for (int i = 0; i < 300; ++i) {
        const usize before = lua_.heapSize();
        ASSERT_TRUE(make.call().has_value());
        ASSERT_GT(lua_.heapSize(), before + 64'000) << "after " << i;
        lua_.collectGarbage(1h);
    }
}

/// For tools, which have no Files and no log
TEST(LuaAlone, RunsTextsOfFiles) {
    Lua lua;
    lua.initAlone();
    const Log log;
    const auto value_r = lua.runFile("tools/a.lua", "local function double(x) return x * 2 end\nreturn { size = double(4),\n    name = 5 }");
    ASSERT_TRUE(value_r.has_value());
    lua::TableReader reader{*value_r, "a"};
    int size = 0;
    std::string name;
    reader.req("size", size);
    reader.req("name", name);
    EXPECT_FALSE(reader.finish());
    EXPECT_EQ(size, 8);
    EXPECT_FALSE(lua.runFile("b.lua", "return 1 +").has_value());
    EXPECT_FALSE(lua.runFile("c.lua", "return try_require('a')").has_value());
    std::vector<std::string> errors;
    std::ranges::transform(lua.errors(), std::back_inserter(errors), [](const auto& error) { return error.substr(0, error.find('\n')); });
    EXPECT_EQ(errors, (std::vector<std::string>{
                          "tools/a.lua:3: a.name: expected a text, got 5",
                          "b.lua:1: unexpected symbol near '<eof>'",
                          "c.lua:1: there is no global \"try_require\"",
                      }));
    EXPECT_EQ(log.text(), "");
}
