#include <algorithm>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "TestUtils.h"
#include "mle/core/Files.h"
#include "mle/core/Paths.h"
#include "mle/lua/Convert.h"
#include "mle/lua/Fn.h"
#include "mle/lua/Lua.h"
#include "mle/utils/Stopwatch.h"

namespace {
struct Enemy {
    f32 hp = 10.0F;

    void hit(f32 damage) { hp -= damage; }
};

/// What a game shows of a wolf
struct Wolf {
    vec2f pos{1, 2};
    Color color = Color::MAGENTA;
    Rectf box{1, 2, 3, 4};
    std::vector<i32> items{1, 2, 3};
    std::map<std::string, f32> prices{{"fur", 2.5F}};
    std::vector<std::vector<std::string>> names{{"a"}, {}};

    [[nodiscard]] const std::vector<i32>& look() const { return items; }
};

/// The state as a game gets it, with the Lua files of the engine.
class BindingsTest : public ::testing::Test {
  protected:
    TempDir dir_;
    ServiceScope<Paths> paths_{Paths::CI{.user_dir = dir_ / "user"}};
    ServiceScope<Files> files_{layersWith(dir_ / "game")};
    Lua lua_;

    void SetUp() override { lua_.init(); }

    /// Runs lines that all have to be true.
    void check(std::initializer_list<const char*> lines) {
        for (const auto* line : lines) {
            const auto value_r = lua_.run(line);
            ASSERT_TRUE(value_r.has_value()) << line;
            EXPECT_EQ(lua::toString(*value_r), "true") << line;
        }
    }

    /// The first line of the message about the last line of this code
    std::string errorOf(const std::string& code) {
        EXPECT_FALSE(lua_.run(code).has_value()) << code;
        const auto text = lua_.errors().empty() ? std::string{} : lua_.errors()[0];
        lua_.clearErrors();
        return text.substr(0, text.find('\n'));
    }
};
}  // namespace

TEST_F(BindingsTest, VectorsCalculate) {
    check({
        "Vec2f(1, 2) + Vec2f(3, 4) == Vec2f(4, 6)",
        "Vec2f(1, 2) - Vec2f(3, 5) == Vec2f(-2, -3)",
        "Vec2f(1, 2) * 2 == Vec2f(2, 4)",
        "2 * Vec2f(1, 2) == Vec2f(2, 4)",
        "Vec2f(1, 2) * Vec2f(3, 4) == Vec2f(3, 8)",
        "Vec2f(3, 6) / 3 == Vec2f(1, 2)",
        "-Vec2f(1, -2) == Vec2f(-1, 2)",
        "Vec2f(1, 2) ~= Vec2f(1, 3)",
        "Vec2f(3, 4):length() == 5",
        "Vec2f(0, 5):normalized() == Vec2f(0, 1)",
        "Vec2f(0, 0):normalized() == Vec2f(0, 0)",
        "Vec3f(1, 2, 3):dot(Vec3f(4, 5, 6)) == 32",
        "Vec2f(1, 1):distance(Vec2f(4, 5)) == 5",
        "Vec2f(0, 10):lerp(Vec2f(10, 20), 0.5) == Vec2f(5, 15)",
        "Vec4f(2) == Vec4f(2, 2, 2, 2)",
        "Vec2i(Vec2f(1.7, -1.7)) == Vec2i(1, -1)",
        "Vec3f(Vec3i(1, 2, 3)) == Vec3f(1, 2, 3)",
        "Vec2i(3, 4) * 2 + Vec2i(1, 1) == Vec2i(7, 9)",
        "tostring(Vec3i(1, 2, 3)) == 'Vec3i(1, 2, 3)'",
        "tostring(Vec2f(0.5, 2)) == 'Vec2f(0.5, 2)'",
        "Vec4f(1, 2, 3, 4).z == 3 and Vec4f(1, 2, 3, 4).w == 4",
    });
}

/// In C++ these would be undefined behaviour.
TEST_F(BindingsTest, LargeNumbersDoNoHarm) {
    check({
        "Vec2i(2147483647, 0) + Vec2i(1, 0) == Vec2i(-2147483648, 0)",
        "Vec2i(-2147483648, 0) - Vec2i(1, 0) == Vec2i(2147483647, 0)",
        "Vec3i(65536, 1, 1) * 65536 == Vec3i(0, 65536, 65536)",
        "-Vec2i(-2147483648, 1) == Vec2i(-2147483648, -1)",
        "Vec2i(Vec2f(1e30, -1e30)) == Vec2i(2147483647, -2147483648)",
        "Vec2i(Vec2f(0/0, 1)) == Vec2i(0, 1)",
        "not Recti(2147483647, 0, 100, 100):intersects(Recti(-2147483648, -2147483648, -1, -1))",
        "Recti(1, 2, 3, 4) == Recti(1, 2, 3, 4)",
    });
}

TEST_F(BindingsTest, WrongArgumentsAreErrorsAndNotCrashes) {
    for (const auto* code : {"Vec2f('a', 2)", "Vec2f(1, 2, 3, 4)", "Vec2f()", "Vec2f(1, 2) + 5", "Vec2f(1, 2) + Vec3f(1, 2, 3)", "Vec2i(1.5, 2)",
                             "Vec2f(1, 2):dot()", "Vec2f(1, 2):dot(nil)", "Vec2f.length()", "Vec2f(1, 2).dot(5)", "Rectf(1, 2)",
                             "Rectf(1, 2, 3, 4):contains(5)", "Stopwatch.reset()", "Color():lighten()", "Color.from_hsv(1)", "('x'):partial_match()"}) {
        EXPECT_EQ(lua_.run(code).error_or(Result::OK), Result::LUA_ERROR) << code;
        lua_.clearErrors();
    }
    EXPECT_TRUE(lua_.run("Vec2f(1, 2) / 0").has_value());
}

TEST_F(BindingsTest, SaysWhatIsWrong) {
    const auto error_of = [&](const std::string& code) { return errorOf("local v = Vec2f(1, 2)\n" + code); };
    EXPECT_EQ(error_of("v:dot(5)"), "console:2: argument 1 of dot cannot be 5, it takes (Vec2f)");
    EXPECT_EQ(error_of("v:lerp(v, 'half')"), "console:2: argument 2 of lerp cannot be \"half\", it takes (Vec2f, number)");
    EXPECT_EQ(error_of("v.dot(Vec3f(1, 2, 3), v)"), "console:2: argument 1 of dot cannot be Vec3f(1, 2, 3), it takes (Vec2f, Vec2f)");
    EXPECT_EQ(error_of("v.dot(v)"), "console:2: argument 2 of dot cannot be nothing, it takes (Vec2f, Vec2f)");
    EXPECT_EQ(error_of("Rectf(1, 2, 3, 4):contains(5)"), "console:2: argument 1 of contains cannot be 5, it takes (Vec2f)");
    EXPECT_EQ(error_of("Color.from_hsv(1, 1, {})"), "console:2: argument 3 of from_hsv cannot be a table, it takes (number, number, number)");
    EXPECT_EQ(error_of("local x = ('x'):partial_match(5)"), "console:2: argument 1 of partial_match cannot be 5, it takes (string)");
    EXPECT_EQ(error_of("local x = v + 5"), "console:2: argument 2 of + cannot be 5, it takes (Vec2f, Vec2f)");
    EXPECT_EQ(error_of("local x = v * {}"), "console:2: wrong arguments for *: (Vec2f(1, 2), a table)");
    EXPECT_EQ(error_of("Vec2f('1', 2)"), "console:2: wrong arguments for Vec2f: (\"1\", 2)");
    EXPECT_EQ(error_of("local x = Vec2f(1, nil)"), "console:2: wrong arguments for Vec2f: (1, nil)");
    EXPECT_EQ(error_of("local x = Color:from_hsv(1, 1, 1)"), "console:2: from_hsv takes no object, write .from_hsv() and not :from_hsv()");
    EXPECT_EQ(error_of("local x = Color.red500"), "console:2: A Color has no \"red500\"");
    EXPECT_EQ(error_of("local x = Vec2f.zero"), "console:2: A Vec2f has no \"zero\"");
    EXPECT_EQ(error_of("local x = Color.from_hvs(1, 1, 1)"), "console:2: A Color has no \"from_hvs\", did you mean \"from_hsv\"?");
    EXPECT_EQ(error_of("local x = Vec2f.x"), "console:2: x needs an object, like object.x");
    EXPECT_EQ(error_of("Vec2f.zero = v"), "console:2: \"zero\" of Vec2f cannot be changed, because everybody uses it");
    EXPECT_EQ(error_of("Vec2f.length = 5"), "console:2: \"length\" of Vec2f cannot be changed, because everybody uses it");
    EXPECT_EQ(error_of("Stopwatch().reset()"), "console:2: reset needs an object, like object:reset()");
    EXPECT_EQ(error_of("v.x = 5"), "console:2: x of Vec2f(1, 2) cannot be changed, make a new one");
    EXPECT_EQ(error_of("Rectf(1, 2, 3, 4).x = 5"), "console:2: x of Rectf(1, 2, 3, 4) cannot be changed, make a new one");
    EXPECT_EQ(error_of("local x = v.z"), "console:2: A Vec2f has no \"z\"");
    EXPECT_EQ(error_of("v:lenght()"), "console:2: A Vec2f has no \"lenght\", did you mean \"length\"?");
    EXPECT_EQ(error_of("v.speed = 5"), "console:2: A Vec2f has no \"speed\"");
    EXPECT_EQ(error_of("local x = v.class_chek"), "console:2: A Vec2f has no \"class_chek\"");  // sol2 has a class_check.
    EXPECT_EQ(error_of("local x = v[('x'):rep(1e6)]"), "console:2: A Vec2f has no \"" + std::string(40, 'x') + "\"...");
    // Lua forgets a function that ends with "return other()". The line that has called it is the best we have.
    EXPECT_EQ(error_of("local function f()\nreturn v:dot(5)\nend\nlocal x = f()"), "console:5: argument 2 of f cannot be 5, it takes (Vec2f, Vec2f)");
    // The text of a script itself stays as it is.
    EXPECT_EQ(error_of("error('stack index 2 is empty')"), "console:2: stack index 2 is empty");
}

/// The error goes from one coroutine to the next, and only the first one knows the function and its arguments.
TEST_F(BindingsTest, WrongCallsInCoroutines) {
    const auto error_of = [&](const std::string& code) { return errorOf("local v = Vec2f(1, 2)\ncoroutine.wrap(function() " + code + " end)()"); };
    EXPECT_EQ(error_of("v:dot(5)"), "console:2: argument 1 of dot cannot be 5, it takes (Vec2f)");
    EXPECT_EQ(error_of("v.dot(v)"), "console:2: argument 2 of dot cannot be nothing, it takes (Vec2f, Vec2f)");
    EXPECT_EQ(error_of("local x = Vec2f(1, 'x')"), "console:2: wrong arguments for Vec2f: (1, \"x\")");
    EXPECT_EQ(error_of("local x = v * {}"), "console:2: wrong arguments for *: (Vec2f(1, 2), a table)");
    EXPECT_EQ(error_of("v.x = 5"), "console:2: x of Vec2f(1, 2) cannot be changed, make a new one");
    EXPECT_EQ(error_of("Stopwatch().reset()"), "console:2: reset needs an object, like object:reset()");
    EXPECT_EQ(error_of("coroutine.wrap(function() coroutine.yield() v:dot('x') end)() coroutine.wrap(function() v:dot(5) end)()"),
              "console:2: argument 1 of dot cannot be 5, it takes (Vec2f)");
    EXPECT_EQ(error_of("local f = coroutine.wrap(function() coroutine.yield() v:lerp(v, 'x') end) f() f()"),
              "console:2: argument 2 of lerp cannot be \"x\", it takes (Vec2f, number)");
    EXPECT_EQ(error_of("error('stack index 2 is empty')"), "console:2: stack index 2 is empty");
}

/// Lua calls these by itself, so there is no name for the message.
TEST_F(BindingsTest, WrongCallsInMetamethods) {
    EXPECT_EQ(errorOf("local t = setmetatable({}, { __index = function(self, key) return Stopwatch.reset() end })\nlocal x = t.x"),
              "console:2: this function needs an object");
    EXPECT_EQ(errorOf("local t = setmetatable({}, { __index = function(self, key) return Vec2f(key) end })\nlocal x = t.big"),
              "console:2: wrong arguments for this function: (\"big\")");
    EXPECT_EQ(errorOf("local t = setmetatable({}, { __newindex = function(self, key, value) return Vec2f(value, key) end })\nt.big = 5"),
              "console:2: wrong arguments for this function: (5, \"big\")");
    EXPECT_EQ(errorOf("local t = setmetatable({}, { __add = function(a, b) return Vec2f(b, 'x') end })\nlocal x = t + 1"),
              "console:2: wrong arguments for +: (1, \"x\")");
}

/// What a game gives to its scripts itself
TEST_F(BindingsTest, ClassesOfTheGame) {
    auto enemy = lua_.newUsertype<Enemy>("Enemy", sol::call_constructor, sol::constructors<Enemy()>());
    enemy["hp"] = &Enemy::hp;
    enemy["hit"] = &Enemy::hit;
    EXPECT_TRUE(lua_.run("Wolf = Enemy() Wolf:hit(3) Wolf.hp = Wolf.hp * 2").has_value());
    EXPECT_EQ(lua::toString(*lua_.run("Wolf.hp")), "14");
    EXPECT_EQ(errorOf("Wolf:hit('much')"), "console:1: argument 1 of hit cannot be \"much\", it takes (number)");
    EXPECT_EQ(errorOf("local x = Wolf.speed"), "console:1: A Enemy has no \"speed\"");
    EXPECT_EQ(errorOf("Wolf:hti(1)"), "console:1: A Enemy has no \"hti\", did you mean \"hit\"?");
    EXPECT_EQ(errorOf("Wolf.hp = 'x'"), "console:1: hp cannot be \"x\", it is a number");
    EXPECT_EQ(errorOf("Enemy.hit(5)"), "console:1: hit needs an object, like object:hit()");
}

/// Scripts get copies, so nobody can read or write what is gone.
TEST_F(BindingsTest, ListsAndMapsAreTables) {
    lua_.newUsertype<Wolf>("Wolf", sol::constructors<Wolf()>(), "items", &Wolf::items, "prices", &Wolf::prices, "names", &Wolf::names, "look", &Wolf::look);
    lua_.setGlobal("sum", [](const std::vector<i32>& values) { return std::ranges::fold_left(values, 0, std::plus{}); });
    lua_.setGlobal("count", [](const std::optional<std::map<std::string, i32>>& values) { return values ? values->size() : 99; });
    Wolf wolf;
    lua_.setGlobal("wolf", &wolf);
    const auto text = [&](const char* code) { return lua::toString(lua_.run(code).value_or(sol::object{})); };
    EXPECT_EQ(text("{ wolf.items, wolf:look(), wolf.prices, wolf.names }"), "{ { 1, 2, 3 }, { 1, 2, 3 }, { fur = 2.5 }, { { \"a\" }, {} } }");
    EXPECT_EQ(text("{ sum(wolf.items), sum({}), count({ a = 1 }), count(), count(nil) }"), "{ 6, 0, 1, 99, 99 }");
    EXPECT_TRUE(lua_.run("for _, item in ipairs(wolf.items) do table.insert(wolf.items, item) end").has_value());
    EXPECT_EQ(wolf.items.size(), 3U);
    EXPECT_TRUE(lua_.run("wolf.items = { 4, 5 } wolf.names = { { 'x', 'y' } }").has_value());
    EXPECT_EQ(wolf.items, (std::vector<i32>{4, 5}));
    EXPECT_EQ(wolf.names.at(0).size(), 2U);

    EXPECT_EQ(errorOf("wolf.items = { 4, 'x' }"), "console:1: items cannot be a table, it is a list of whole number");
    EXPECT_EQ(errorOf("wolf.items = 5"), "console:1: items cannot be 5, it is a list of whole number");
    EXPECT_EQ(errorOf("wolf.names = { {}, { 5 } }"), "console:1: names cannot be a table, it is a list of list of string");
    EXPECT_EQ(errorOf("wolf.prices = { fur = 'x' }"), "console:1: prices cannot be a table, it is a table of number");
    EXPECT_EQ(errorOf("sum({ 1, nil, 3 })"), "console:1: argument 1 of sum cannot be a table, it takes (list of whole number)");
    EXPECT_EQ(errorOf("sum({ x = 1 })"), "console:1: argument 1 of sum cannot be a table, it takes (list of whole number)");
    EXPECT_EQ(errorOf("count({ a = 1.5 })"), "console:1: argument 1 of count cannot be a table, it takes (table of whole number?)");
    EXPECT_EQ(wolf.items.size(), 2U);
}

TEST_F(BindingsTest, ScriptsMayKeepWhatTheyGet) {
    lua_.newUsertype<Wolf>("Wolf", sol::constructors<Wolf()>(), "pos", &Wolf::pos, "color", &Wolf::color, "box", &Wolf::box);
    lua_.setGlobal("collect", [this] { lua_gc(lua_.sol_.lua_state(), LUA_GCCOLLECT, 0); });
    auto wolf = std::make_unique<Wolf>();
    lua_.setGlobal("wolf", wolf.get());
    const lua::Fn on_move{lua_.run("function(pos) Pos = pos end").value()};
    EXPECT_TRUE(on_move.call(wolf->pos).has_value());
    EXPECT_TRUE(lua_.run("Start = { wolf.pos, wolf.color, wolf.box } wolf.pos = Vec2f(3, 4)").has_value());
    EXPECT_EQ(wolf->pos, vec2f(3, 4));
    wolf->box = {};
    wolf.reset();
    EXPECT_EQ(lua::toString(*lua_.run("Pos")), "Vec2f(1, 2)");
    EXPECT_EQ(lua::toString(*lua_.run("Start")), "{ Vec2f(1, 2), Color(1, 0, 1, 1), Rectf(1, 2, 3, 4) }");
    EXPECT_EQ(lua::toString(*lua_.run("(function() local pos = Wolf.new().pos collect() collect() return pos end)()")), "Vec2f(1, 2)");
}

/// The functions in a metatable trust their arguments.
TEST_F(BindingsTest, ObjectsHideTheirMetatable) {
    lua_.setGlobal("shared", [] { return std::make_shared<Wolf>(); });  // A class that has no name in Lua
    EXPECT_EQ(lua::toString(*lua_.run("{ getmetatable(shared()), getmetatable(Vec2f(1, 2)), getmetatable('') }")), "{ false, false, false }");
    check({"(function() local meta = {} return getmetatable(setmetatable({}, meta)) == meta end)()"});
}

TEST_F(BindingsTest, ArgumentsOfTheFunctionsOfAGame) {
    std::vector<std::string> calls;
    lua_.setGlobal("play", [&](const std::string& name, sol::optional<f32> volume) { calls.push_back(fmt::format("{} {}", name, volume.value_or(-1.0F))); });
    lua_.setGlobal("on", [&](const std::string& name, const lua::Fn& f) { calls.push_back(fmt::format("{} {}", name, f.call<int>(2).value_or(0))); });
    lua_.setGlobal("mute", [&](u8 bus, std::optional<bool> on) { calls.push_back(fmt::format("mute {} {}", bus, on.value_or(true))); });
    EXPECT_TRUE(lua_.run("play('a') play('b', 1) play('c', nil) on('d', function(n) return n * 2 end) mute(255) mute(0, false)").has_value());
    EXPECT_EQ(calls, (std::vector<std::string>{"a -1", "b 1", "c -1", "d 4", "mute 255 true", "mute 0 false"}));
    calls.clear();
    EXPECT_EQ(errorOf("play('a', 'loud')"), "console:1: argument 2 of play cannot be \"loud\", it takes (string, number?)");
    EXPECT_EQ(errorOf("play('a', {})"), "console:1: argument 2 of play cannot be a table, it takes (string, number?)");
    EXPECT_EQ(errorOf("on('a', 5)"), "console:1: argument 2 of on cannot be 5, it takes (string, function)");
    EXPECT_EQ(errorOf("on('a')"), "console:1: argument 2 of on cannot be nothing, it takes (string, function)");
    EXPECT_EQ(errorOf("mute(256)"), "console:1: argument 1 of mute cannot be 256, it takes (whole number, boolean?)");
    EXPECT_EQ(errorOf("mute(-1)"), "console:1: argument 1 of mute cannot be -1, it takes (whole number, boolean?)");
    EXPECT_EQ(errorOf("mute(1, 'x')"), "console:1: argument 2 of mute cannot be \"x\", it takes (whole number, boolean?)");
    EXPECT_TRUE(calls.empty());
}

/// Only C++ makes them.
TEST_F(BindingsTest, AClassWithoutAConstructor) {
    auto enemy = lua_.newUsertype<Enemy>("Enemy", sol::no_constructor);
    enemy["hp"] = &Enemy::hp;
    lua_.setGlobal("Wolf", Enemy{});
    EXPECT_EQ(lua::toString(*lua_.run("Wolf.hp")), "10");
    for (const auto* code : {"Enemy()", "Enemy.new()", "Enemy.new(Wolf)"}) {
        EXPECT_FALSE(lua_.run(code).has_value()) << code;
    }
}

/// The time grows with the number of letters, and not with its square.
TEST_F(BindingsTest, VeryLongNames) {
    const Stopwatch watch;
    for (const auto* code : {"Color(('x'):rep(1e6))", "Color('#' .. ('f'):rep(1e6))", "local x = Vec2f(1, 2)[('x'):rep(1e6)]", "require(('x'):rep(1e6))"}) {
        std::ignore = lua_.run(code);
        ASSERT_FALSE(lua_.errors().empty()) << code;
        lua_.clearErrors();
    }
    EXPECT_LT(watch.elapsedSec(), 30.0) << "Each of them takes more than 10 s when it is the square";
}

TEST_F(BindingsTest, TimeIsInSecondsAndMilliseconds) {
    check({"(function() local w = Stopwatch() local a, b, c = w:elapsed_ms(), w:elapsed_sec(), w:elapsed_ms() return a <= b * 1000 and b * 1000 <= c end)()"});
}

TEST_F(BindingsTest, RectanglesHaveTheirParts) {
    check({
        "Rectf(1, 2, 3, 4).x == 1 and Rectf(1, 2, 3, 4).y == 2",
        "Rectf(1, 2, 3, 4).width == 3 and Rectf(1, 2, 3, 4).height == 4",
        "Rectf(Vec2f(1, 2), Vec2f(3, 4)).pos == Vec2f(1, 2)",
        "Recti(1, 2, 3, 4).size == Vec2i(3, 4)",
        "Rectf(0, 0, 10, 10):contains(Vec2f(5, 5))",
        "not Rectf(0, 0, 10, 10):contains(Vec2f(11, 5))",
        "Rectf(0, 0, 10, 10):intersects(Rectf(5, 5, 10, 10))",
        "not Rectf(0, 0, 10, 10):intersects(Rectf(20, 0, 5, 5))",
        "tostring(Recti(1, 2, 3, 4)) == 'Recti(1, 2, 3, 4)'",
    });
}

TEST_F(BindingsTest, ColorsComeFromTextNamesAndNumbers) {
    check({
        "Color('#FF0000') == Color(1, 0, 0)",
        "Color(1, 0, 0, 0.5).a == 0.5",
        "Colors.red == Color('#FF0000')",
        "Color('red500') == Color('#ef4444')",
        "Color('#FF0000'):with_a(0.25).a == 0.25",
        "Color(0, 0, 0):mix(Color(1, 1, 1), 0.5).g == 0.5",
        "Color.from_hsv(120, 1, 1) == Color(0, 1, 0)",
        "select('#', Color(1, 0, 0):to_hsv()) == 3",
        "Color(1, 0, 0):to_linear() == Color(1, 0, 0)",
        "Color(0.5, 0.5, 0.5):to_linear().r < 0.3 and math.abs(Color(0.5, 0.5, 0.5):to_linear():to_srgb().r - 0.5) < 0.001",
    });
    EXPECT_FALSE(lua_.run("Colors.rde").has_value());
    lua_.clearErrors();

    // A wrong color is easy to see, and the script goes on.
    check({"Color('no color') == Color(1, 0, 1)"});
    ASSERT_EQ(lua_.errors().size(), 1U);
    EXPECT_TRUE(lua_.errors()[0].starts_with("console:1: expected a color like \"#FF8800\"")) << lua_.errors()[0];
    lua_.clearErrors();
    check({"Color(255, 128, 0) == Color(1, 0, 1)"});
    ASSERT_EQ(lua_.errors().size(), 1U);
    EXPECT_TRUE(lua_.errors()[0].starts_with("console:1: expected numbers from 0 to 1 for a color, got (255, 128, 0, 1)")) << lua_.errors()[0];
}

TEST_F(BindingsTest, HelpersForTablesNumbersAndText) {
    EXPECT_TRUE(
        lua_.run("A = { 1, x = { y = 1, z = { 1, 2, 3 } } } B = table.deep_copy(A) M = table.merged(A, { x = { y = 2, z = { 9 } }, w = 4 })").has_value());
    check({
        "B ~= A and B.x ~= A.x and B.x.y == 1 and B[1] == 1",
        "table.copy(A) ~= A and table.copy(A).x == A.x",
        "M[1] == 1 and M.x.y == 2 and #M.x.z == 1 and M.x.z[1] == 9 and M.w == 4",
        "A.x.y == 1 and A.w == nil",
        "table.contains({ 1, 2 }, 2) and not table.contains({ 1, 2 }, 3)",
        "table.find({ 'a', 'b' }, 'b') == 2 and table.find({}, 1) == nil",
        "#table.where({ 1, 5, 3 }, function(n) return n > 2 end) == 2 and table.where({ 1, 5 }, function(n) return n > 2 end)[1] == 5",
        "table.map({ 1, 2 }, function(n) return n * 2 end)[2] == 4 and #table.map({}, tostring) == 0",
        "math.clamp(5, 1, 3) == 3 and math.clamp(-5, 1, 3) == 1 and math.clamp(2, 1, 3) == 2",
        "math.lerp(10, 20, 0.25) == 12.5",
        "math.round(2.5) == 3 and math.round(-2.4) == -2 and math.round(7, 5) == 5",
        "#string.split('a,b,,c', ',') == 4 and string.split('a,b,,c', ',')[3] == '' and #string.split('', ',') == 1",
        "string.split('a.b', '.')[2] == 'b'",
        "string.trim('  a b \\n') == 'a b' and string.trim('') == ''",
        "('Fire Staff'):partial_match('fst') and not ('Fire Staff'):partial_match('tsf')",
    });
    ASSERT_TRUE(lua_.run("S = '' for key, value in table.sorted_pairs({ b = 2, 7, a = 1, [10] = 3, [-1] = 4, c = false }) do "
                         "S = S .. key .. '=' .. tostring(value) .. ' ' end")
                    .has_value());
    ASSERT_TRUE(lua_.run("R = { a = 1, b = 2, c = 3 } N = 0 for key in table.sorted_pairs(R) do N = N + 1 R.b = nil end assert(N == 2)").has_value());
    EXPECT_TRUE(lua_.run("Ok = S == '-1=4 1=7 10=3 a=1 b=2 c=false '").has_value() && lua_.getGlobal("Ok").as<bool>());
    EXPECT_TRUE(lua_.run("local loop = {} loop.self = loop local c = table.deep_copy(loop) Ok = c.self == c and c ~= loop").has_value());
    check({"Ok"});
    EXPECT_TRUE(lua_.run("Meta = { __index = { y = 5 } } C = { w = {} } N = table.merged(A, C)").has_value());
    check({
        "table.deep_copy(setmetatable({}, Meta)).y == 5",
        "N.w ~= C.w and N.x ~= A.x",  // Nobody who changes the new one changes the others.
    });
    EXPECT_TRUE(
        lua_.run("Strict = setmetatable({}, { __index = function(_, key) error(key) end }) S = table.merged(Strict, { hover = { a = 1 } })").has_value())
        << "a table that has no other keys gets a new one";
    check({"S.hover.a == 1"});
    for (const auto* call : {"('abc'):split('')", "string.split('abc')"}) {
        EXPECT_EQ(errorOf(call), "console:1: the text between two parts is missing, like string.split(text, \",\")") << call;
    }
}
