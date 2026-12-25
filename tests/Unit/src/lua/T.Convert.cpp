#include "LuaTest.h"
#include "mle/utils/Stopwatch.h"

namespace {
enum class Shape : u8 { CIRCLE, SQUARE, LONG_NAME };

/// Knows itself what it looks like in Lua: a number of degrees.
struct Angle {
    f32 radians = 0.0F;

    static std::expected<Angle, std::string> fromLua(const sol::object& v) {
        return lua::to<f32>(v).transform([](f32 degrees) { return Angle{glm::radians(degrees)}; });
    }
};

class ConvertTest : public LuaTest {
  protected:
    /// What lua::to<T>() says about a value it does not take.
    template <typename T>
    std::string errorOf(const std::string& code) {
        const auto value_r = lua::to<T>(eval(code));
        return value_r ? "no error" : value_r.error();
    }

    void addColors() {
        auto colors = lua_.createTable();
        colors["red"] = Color::RED;
        colors["dark_gray"] = Color::DARK_GRAY;
        lua_.setGlobal("Colors", colors);
    }
};
}  // namespace

TEST_F(ConvertTest, TakesNumbersThatFit) {
    EXPECT_EQ(eval<f32>("1.5"), 1.5F);
    EXPECT_EQ(eval<i32>("-7"), -7);
    EXPECT_EQ(eval<u8>("255"), 255);
    EXPECT_EQ(eval<u64>("2^53"), 1ULL << 53U);
    EXPECT_EQ(eval<f32>("math.huge"), std::numeric_limits<f32>::infinity());
}

TEST_F(ConvertTest, RefusesNumbersThatDoNotFit) {
    EXPECT_EQ(errorOf<i32>("1.5"), "expected a whole number, got 1.5");
    EXPECT_EQ(errorOf<i32>("0/0"), "expected a whole number, got nan");
    EXPECT_EQ(errorOf<f32>("0/0"), "expected a number, got nan");
    EXPECT_EQ(errorOf<i32>("math.huge"), "expected a whole number from -2147483648 to 2147483647, got inf");
    EXPECT_EQ(errorOf<u8>("256"), "expected a whole number from 0 to 255, got 256");
    EXPECT_EQ(errorOf<u32>("-1"), "expected a whole number from 0 to 4294967295, got -1");
    EXPECT_NE(errorOf<u64>("2^64"), "no error");
    EXPECT_NE(errorOf<f32>("1e300"), "no error");
    EXPECT_EQ(errorOf<f32>("'12'"), "expected a number, got \"12\"");  // Lua itself would take this one.
}

TEST_F(ConvertTest, DoesNotGuessBetweenTypes) {
    EXPECT_EQ(errorOf<bool>("1"), "expected true or false, got 1");
    EXPECT_EQ(errorOf<bool>("nil"), "expected true or false, got nil");
    EXPECT_EQ(errorOf<std::string>("5"), "expected a text, got 5");
    EXPECT_EQ(errorOf<sol::table>("'x'"), "expected a table, got \"x\"");
    EXPECT_EQ(errorOf<lua::Fn>("{}"), "expected a function, got a table");
    EXPECT_FALSE(eval<bool>("false"));
    EXPECT_EQ(eval<std::string>("'a\\0b'"), (std::string{"a\0b", 3}));
}

TEST_F(ConvertTest, TakesEnumsByName) {
    EXPECT_EQ(eval<Shape>("'square'"), Shape::SQUARE);
    EXPECT_EQ(eval<Shape>("'LONG_NAME'"), Shape::LONG_NAME);
    EXPECT_EQ(errorOf<Shape>("'triangle'"), "expected circle, square or long_name, got \"triangle\"");
    EXPECT_EQ(errorOf<Shape>("1"), "expected circle, square or long_name, got 1");
    EXPECT_EQ(errorOf<Result>("'not_fuond'"),
              fmt::format("expected one of {} names, got \"not_fuond\", did you mean \"not_found\"?", std::to_underlying(Result::DEVICE_LOST) + 1));
    const auto text = errorOf<Result>("'wolf'");
    EXPECT_TRUE(text.starts_with("expected ok, ") && text.contains(" not_found, ") && text.ends_with(", got \"wolf\"")) << text;
}

/// Some versions of the standard library copy iterators, and those of sol2 take their values from the stack of Lua when they are destroyed.
TEST_F(ConvertTest, LeavesTheStackAlone) {
    const auto table = eval("{ 1, 2 }");
    lua_State* const L = table.lua_state();
    lua_settop(L, 0);
    for (int i = 1; i <= 5; ++i) {
        lua_pushinteger(L, i);
    }
    EXPECT_EQ(lua::to<vec2f>(table), vec2f(1.0F, 2.0F));
    EXPECT_FALSE(lua::to<vec3f>(table).has_value());
    ASSERT_EQ(lua_gettop(L), 5);
    for (int i = 1; i <= 5; ++i) {
        EXPECT_EQ(lua_tointeger(L, i), i);
    }
    lua_settop(L, 0);
    lua_.setGlobal("sum", [](const sol::object& a, const sol::object& b, f32 c) { return lua::to<vec2f>(a)->x + lua::to<vec2f>(b)->x + c; });
    EXPECT_EQ(eval<f32>("sum({ 1, 2 }, { 10, 20 }, 100)"), 111.0F);
}

TEST_F(ConvertTest, TakesVectorsInEveryForm) {
    EXPECT_EQ(eval<vec2f>("{1, 2.5}"), vec2f(1.0F, 2.5F));
    EXPECT_EQ(eval<vec3f>("{x = 1, z = 3, y = 2}"), vec3f(1.0F, 2.0F, 3.0F));
    EXPECT_EQ(eval<vec4i>("7"), vec4i(7));
    EXPECT_EQ(eval<vec2f>("Vec2f(1, 2)"), vec2f(1.0F, 2.0F));
    EXPECT_EQ(eval<vec3i>("Vec3i(1, 2, 3)"), vec3i(1, 2, 3));
}

TEST_F(ConvertTest, SaysWhatIsWrongWithAVector) {
    EXPECT_EQ(errorOf<vec2f>("{1}"), "y of {x, y}: expected a number, got nil");
    EXPECT_EQ(errorOf<vec2f>("{x = 1, z = 2}"), "y of {x, y}: expected a number, got nil");
    EXPECT_EQ(errorOf<vec3f>("{1, 'two', 3}"), "y of {x, y, z}: expected a number, got \"two\"");
    EXPECT_EQ(errorOf<vec2f>("{1, 2, 3}"), "expected {x, y}, got 3 values");
    EXPECT_EQ(errorOf<vec2i>("{1, 2.5}"), "y of {x, y}: expected a whole number, got 2.5");
    EXPECT_EQ(errorOf<vec2f>("Vec3f(1, 2, 3)"), "expected {x, y}, got Vec3f(1, 2, 3)");
    EXPECT_EQ(errorOf<vec2f>("true"), "expected {x, y}, got true");
}

TEST_F(ConvertTest, TakesRectangles) {
    EXPECT_EQ(eval<Recti>("{1, 2, 3, 4}"), Recti(1, 2, 3, 4));
    EXPECT_EQ(eval<Recti>("{x = 1, y = 2, width = 3, height = 4}"), Recti(1, 2, 3, 4));
    EXPECT_EQ(eval<Recti>("Recti(1, 2, 3, 4)"), Recti(1, 2, 3, 4));
    EXPECT_EQ(errorOf<Rectf>("{1, 2, 3}"), "height of {x, y, width, height}: expected a number, got nil");
}

TEST_F(ConvertTest, TakesColorsInEveryForm) {
    addColors();
    EXPECT_EQ(eval<Color>("'#FF0000'"), Color::RED);
    EXPECT_EQ(eval<Color>("'red'"), Color::RED);
    EXPECT_EQ(eval<Color>("{1, 0, 0}"), Color::RED);
    EXPECT_EQ(eval<Color>("{r = 1, g = 0, b = 0, a = 0.5}"), (Color{1.0F, 0.0F, 0.0F, 0.5F}));
    EXPECT_EQ(eval<Color>("Color('red')"), Color::RED);
    EXPECT_EQ(errorOf<Color>("'dark_grey'"), "expected a color like \"#FF8800\" or a name from Colors, got \"dark_grey\", did you mean \"dark_gray\"?");
    EXPECT_EQ(errorOf<Color>("{255, 0, 0}"), "r of {r, g, b}: expected a number from 0 to 1, got 255");
    EXPECT_EQ(errorOf<Color>("5"), "expected a color, got 5");
}

TEST_F(ConvertTest, WorksWithoutNamedColors) {
    lua_.setGlobal("Colors", sol::nil);
    EXPECT_EQ(eval<Color>("'#00FF00'"), Color::GREEN);
    EXPECT_NE(errorOf<Color>("'red'"), "no error");
}

TEST_F(ConvertTest, TakesLists) {
    EXPECT_EQ(eval<std::vector<int>>("{3, 1, 2}"), (std::vector{3, 1, 2}));
    EXPECT_TRUE(eval<std::vector<int>>("{}").empty());
    EXPECT_EQ(eval<std::vector<std::vector<int>>>("{{1}, {2, 3}}"), (std::vector<std::vector<int>>{{1}, {2, 3}}));
    EXPECT_EQ(errorOf<std::vector<int>>("{1, 'x', 3}"), "[2]: expected a whole number, got \"x\"");
    EXPECT_EQ(errorOf<std::vector<int>>("{1, nil, 3}"), "expected a list without gaps, [2] is missing");
    EXPECT_EQ(errorOf<std::vector<int>>("{1, 2, size = 3}"), "expected a list, got a table with the key \"size\"");
    EXPECT_EQ(errorOf<std::vector<int>>("5"), "expected a list, got 5");
}

TEST_F(ConvertTest, ATypeCanHaveItsOwnForm) {
    EXPECT_EQ(eval<Angle>("90").radians, glm::radians(90.0F));
    EXPECT_EQ(errorOf<std::vector<Angle>>("{ 90, 'x' }"), "[2]: expected a number, got \"x\"");
}

TEST_F(ConvertTest, NilIsAnEmptyOptional) {
    EXPECT_EQ(eval<std::optional<int>>("nil"), std::nullopt);
    EXPECT_EQ(eval<std::optional<int>>("5"), 5);
    EXPECT_NE(errorOf<std::optional<int>>("'5'"), "no error");
}

TEST_F(ConvertTest, TakesObjectsOfTheRightClassOnly) {
    EXPECT_FALSE(eval("Watch = Stopwatch()").valid());
    const auto pointer_r = lua::to<Stopwatch*>(eval("Watch"));
    ASSERT_TRUE(pointer_r.has_value());
    EXPECT_EQ(*pointer_r, lua::to<Stopwatch*>(eval("Watch")).value_or(nullptr));  // Not a copy
    EXPECT_EQ(errorOf<Stopwatch*>("Vec2f(1, 2)"), "expected a Stopwatch, got Vec2f(1, 2)");
    EXPECT_EQ(errorOf<vec2f>("Watch"), "expected {x, y}, got a Stopwatch");
}

/// So C++ may keep it when the coroutine is gone.
TEST_F(ConvertTest, ValuesFromACoroutineBelongToTheMainThread) {
    sol::table table;
    sol::object object;
    lua_.setGlobal("keep", [&](const sol::object& value) {
        table = *lua::to<sol::table>(value);
        object = *lua::to<sol::object>(value);
    });
    eval("coroutine.wrap(function() keep({ 5 }) end)()");
    EXPECT_EQ(table.lua_state(), lua_.sol_.lua_state());
    EXPECT_EQ(object.lua_state(), lua_.sol_.lua_state());
}

TEST_F(ConvertTest, MessagesDoNotRepeatLongTexts) {
    EXPECT_LT(errorOf<f32>("string.rep('x', 10000)").size(), 100U);
    for (const auto* begin : {"", "a"}) {
        const auto text = errorOf<f32>(fmt::format("'{}' .. string.rep('\xc3\xa4', 50)", begin));
        EXPECT_TRUE(text.ends_with("\xc3\xa4\"...")) << "No half characters: " << text;
    }
}

TEST_F(ConvertTest, AnEmptyObjectIsNil) {
    EXPECT_FALSE(lua::to<int>(sol::object{}).has_value());
    EXPECT_FALSE(lua::to<Stopwatch*>(sol::object{}).has_value());
    EXPECT_FALSE(lua::to<sol::table>(sol::object{}).has_value());
    EXPECT_FALSE(lua::to<Color>(sol::object{}).has_value());
    EXPECT_TRUE(lua::to<std::optional<int>>(sol::object{}).has_value());
    EXPECT_TRUE(lua::to<sol::object>(sol::object{}).has_value());
    EXPECT_EQ(lua::toString(sol::object{}), "nil");
}

TEST_F(ConvertTest, PrintsValuesAsLuaCode) {
    EXPECT_EQ(lua::toString(eval("{3, 4, name = 'a \"b\"\\n', [10] = true, ['two words'] = 1.5}")),
              R"({ 3, 4, [10] = true, name = "a \"b\"\n", ["two words"] = 1.5 })");
    EXPECT_EQ(lua::toString(eval("{}")), "{}");
    EXPECT_EQ(lua::toString(eval("{ pos = Vec2f(1, 2), f = print }")), "{ f = a function, pos = Vec2f(1, 2) }");
    EXPECT_EQ(lua::toString(eval(R"({ first = string.rep("a", 60), second = { string.rep("b", 60) } })")),
              fmt::format("{{\n    first = \"{}\",\n    second = {{ \"{}\" }},\n}}", std::string(60, 'a'), std::string(60, 'b')));
}

TEST_F(ConvertTest, PrintsTablesThatContainThemselves) {
    EXPECT_FALSE(eval("Loop = { a = {} }").valid());
    EXPECT_FALSE(eval("Loop.a.up = Loop").valid());
    EXPECT_EQ(lua::toString(eval("Loop")), "{ a = { up = {...} } }");
    EXPECT_FALSE(eval("Deep = {}").valid());
    ASSERT_TRUE(lua_.run("local t = Deep for i = 1, 100000 do t.x = {} t = t.x end").has_value());
    EXPECT_LT(lua::toString(eval("Deep")).size(), 1000U);

    // 40 enemies that all know each other
    ASSERT_TRUE(lua_.run("Enemies = {} for i = 1, 40 do Enemies[i] = { near = Enemies } end").has_value());
    ASSERT_TRUE(lua_.run("for i = 1, 40 do Enemies[i] = { hp = i } end for _, e in ipairs(Enemies) do e.near = table.copy(Enemies) end").has_value());
    const auto text = lua::toString(eval("Enemies"));
    EXPECT_LT(text.size(), 1'000'000U);
    EXPECT_TRUE(text.contains("...")) << "It says that something is missing";
}
