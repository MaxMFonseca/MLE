#include <memory>

#include "LuaTest.h"
#include "mle/lua/Batch.h"
#include "mle/utils/RNG.h"

namespace {
struct Mind {
    u32 id = 0;
    f32 x = 0.0F;
    f32 y = 0.0F;
    f32 vx = 0.0F;
    f32 vy = 0.0F;
    bool attacks = false;
};
const std::initializer_list<lua::Batch<Mind>::Member> MIND{{"id", &Mind::id}, {"x", &Mind::x},   {"y", &Mind::y},
                                                           {"vx", &Mind::vx}, {"vy", &Mind::vy}, {"attacks", &Mind::attacks}};
}  // namespace

TEST_F(LuaTest, BatchDoesTheSameAsSingleCalls) {
    write("enemy", R"lua(local M = {}
local function decide(x, y, px, py)
	local dx, dy = px - x, py - y
	local distance = math.sqrt(dx * dx + dy * dy)
	if distance < 1.5 then return 0, 0, true end
	return dx / distance, dy / distance, false
end
function M.single(x, y, px, py)
	local vx, vy, attacks = decide(x, y, px, py)
	return { vx, vy, attacks and 1 or 0 }
end
function M.think(e, px, py)
	e.vx, e.vy, e.attacks = decide(e.x, e.y, px, py)
end
return M)lua");
    const auto module = lua_.require("enemy")->as<sol::table>();
    const lua::Fn single{module["single"]};
    const lua::Fn think{module["think"]};
    lua::Batch<Mind> minds{lua_, MIND};
    RNG rng{2};
    for (const usize count : {usize{1'000}, usize{0}, usize{1}, usize{3'000}, usize{70}}) {
        const auto rows = minds.rows(count);
        ASSERT_EQ(rows.size(), count);
        for (Mind& e : rows) {
            e = {.x = rng.rngf(-5.0F, 5.0F), .y = rng.rngf(-5.0F, 5.0F)};
        }
        minds.run(think, 1.0F, 2);
        for (const Mind& e : rows) {
            const auto expected = single.call<vec3f>(e.x, e.y, 1.0F, 2).value_or(vec3f{-1.0F});
            ASSERT_EQ((vec3f{e.vx, e.vy, e.attacks ? 1.0F : 0.0F}), expected);
        }
    }
    EXPECT_TRUE(lua_.errors().empty());
}

/// A game has a function for each state of each kind of enemy. When LuaJIT has no room for all of them, it throws all compiled code away,
/// and then some steps take milliseconds.
TEST_F(LuaTest, BatchKeepsTheCompiledCodeOfManyFunctions) {
    write("enemies", R"lua(local M = {}
for i = 1, 100 do
	M[i] = function(e, x, y)
		local distance = math.abs(x - e.x)
		local wave = math.sin(distance * i)
		if e.id % 3 == 0 then
			if distance > i % 5 then e.vx = (x - e.x) / distance + wave else e.attacks = true end
		elseif e.id % 3 == 1 then
			if distance < i % 7 then e.vy = y - e.y else e.vy = wave end
		elseif distance > i % 9 then
			e.vy = 0
		end
		e.vx = math.max(-5, math.min(5, e.vx))
	end
end
return M)lua");
    const auto enemies = lua_.require("enemies")->as<sol::table>();
    int flushes = 0;
    const auto count = [&](const std::string& what) { flushes += what == "flush" ? 1 : 0; };
    const sol::table loaded = sol::state_view{enemies.lua_state()}.registry()["_LOADED"];
    loaded["jit"]["attach"].get<sol::protected_function>()(sol::as_function(count), "trace");
    lua::Batch<Mind> minds{lua_, MIND};
    RNG rng{3};
    for (int step = 0; step < 100; ++step) {
        for (int i = 1; i <= 100; ++i) {
            for (Mind& e : minds.rows(12)) {
                e = {.id = as<u32>(rng.rngu(0, 9)), .x = rng.rngf(-9.0F, 9.0F)};
            }
            minds.run(lua::Fn{enemies[i]}, 1.0F, 2.0F);
        }
    }
    EXPECT_EQ(flushes, 0);
    EXPECT_TRUE(lua_.errors().empty());
}

TEST_F(LuaTest, BatchLeavesOutARowThatFails) {
    write("enemy", R"lua(return function(e, target)
	e.vx = 5
	if e.id % 10 == 3 then
		e.vy = target.speed
	end
	e.attacks = true
end)lua");
    const lua::Fn think{*lua_.require("enemy")};
    lua::Batch<Mind> minds{lua_, MIND};
    const auto rows = minds.rows(100);
    for (u32 i = 0; i < 100; ++i) {
        rows[i].id = i;
        rows[i].vx = 1.0F;
    }
    minds.run(think, sol::nil);
    for (const Mind& e : rows) {
        const bool has_failed = e.id % 10 == 3;
        EXPECT_EQ(e.vx, has_failed ? 1.0F : 5.0F) << "as it was before";
        EXPECT_EQ(e.attacks, !has_failed);
    }
    ASSERT_EQ(lua_.errors().size(), 1U) << "Only once for all of them";
    EXPECT_TRUE(lua_.errors()[0].contains("enemy.lua:4: in function")) << lua_.errors()[0];
    EXPECT_EQ(takeError(), "enemy.lua:4: attempt to index local 'target' (a nil value)");
}

TEST_F(LuaTest, BatchNamesTheFileOfEachFunctionThatFails) {
    lua::Batch<Mind> minds{lua_, MIND};
    // "return f()" leaves no trace of the function that it is in.
    for (const std::string name : {"enemy", "boss"}) {
        write(name, "return function(e)\n\treturn error(\"no target\")\nend");
        minds.rows(1);
        minds.run(lua::Fn{*lua_.require(name)});
        EXPECT_EQ(takeError(), name + ".lua:1: no target");
    }
}

TEST_F(LuaTest, BatchHasAllKindsOfNumbers) {
    struct Numbers {
        bool flag = true;
        i8 a = -100;
        u8 b = 200;
        i16 c = -30'000;
        u16 d = 60'000;
        i32 e = -2'000'000'000;
        u32 f = 4'000'000'000;
        f32 g = 0.5F;
        f64 h = 1e300;
        bool last = false;
    };
    using Batch = lua::Batch<Numbers>;
    Batch batch{lua_,
                {{"flag", &Numbers::flag},
                 {"a", &Numbers::a},
                 {"b", &Numbers::b},
                 {"c", &Numbers::c},
                 {"d", &Numbers::d},
                 {"e", &Numbers::e},
                 {"f", &Numbers::f},
                 {"g", &Numbers::g},
                 {"h", &Numbers::h},
                 {"last", &Numbers::last}}};
    const auto rows = batch.rows(2);
    std::string text;
    lua_.setGlobal("keep", [&](const std::string& s) { text = s; });
    batch.run(lua::Fn{eval("function(r) keep(tostring(r)) r.a = r.a + 1 r.f = r.f - 1 r.h = r.h / 2 r.last = not r.last end")});
    EXPECT_EQ(text, "Numbers { flag = true, a = -100, b = 200, c = -30000, d = 60000, e = -2000000000, f = 4000000000, g = 0.5, h = 1e+300, last = false }");
    EXPECT_EQ(rows[1].a, -99);
    EXPECT_EQ(rows[1].f, 3'999'999'999U);
    EXPECT_EQ(rows[1].h, 5e299);
    EXPECT_TRUE(rows[1].last);
}

TEST_F(LuaTest, BatchSaysWhatIsWrongWithARow) {
    lua::Batch<Mind> minds{lua_, MIND};
    const auto error_of = [&](const std::string& code) {
        minds.rows(3);
        minds.run(lua::Fn{eval("function(e) " + code + " end")});
        return takeError();
    };
    EXPECT_EQ(error_of("return e.sped"), "console:1: a Mind has no \"sped\", only id, x, y, vx, vy, attacks");
    EXPECT_EQ(error_of("e.sped = 1"), "console:1: a Mind has no \"sped\", only id, x, y, vx, vy, attacks");
    EXPECT_EQ(error_of("e.x = 'far'"), "console:1: cannot convert 'string' to 'float'");
    EXPECT_EQ(error_of("e.x = nil"), "console:1: cannot convert 'nil' to 'float'");
    std::string printed;
    lua_.setGlobal("keep", [&](const sol::object& row) { printed = lua::toString(row); });
    minds.rows(1);
    minds.run(lua::Fn{eval("function(e) e.x = 2 keep(e) end")});
    EXPECT_EQ(printed, "Mind { id = 0, x = 2, y = 0, vx = 0, vy = 0, attacks = false }") << "for print(e)";
}

/// With the ffi library a script could read and write all memory.
TEST_F(LuaTest, BatchGivesScriptsNoWayToTheMemory) {
    eval("1LL");  // LuaJIT opens the library for such a number.
    lua::Batch<Mind> minds{lua_, MIND};
    minds.rows(2);
    write("probe", R"lua(return function(e, found)
	local seen = {}
	local function visit(value, path)
		if seen[value] then return end
		seen[value] = true
		if type(value) == "table" then
			for key, inner in pairs(value) do visit(inner, path .. "." .. tostring(key)) end
			local meta = getmetatable(value)
			if type(meta) == "table" then visit(meta, path .. "<meta>") end
		end
		for _, name in ipairs({ "cdef", "cast", "typeof", "metatype" }) do
			if type(value) == "table" and rawget(value, name) then found(path .. "." .. name) end
		end
	end
	if getmetatable("") then found("the metatable of texts") end
	for _, name in ipairs({ "string", "table", "math", "bit", "coroutine", "Colors", "Vec2f" }) do
		visit(({ string = string, table = table, math = math, bit = bit, coroutine = coroutine, Colors = Colors, Vec2f = Vec2f })[name], name)
	end
	if try_require("ffi") ~= nil then found("ffi") end
	if type(getmetatable(e)) ~= "string" then found("the metatable of a row") end
	for name, try in pairs({
		next_row = function() return e + 1 end,
		first = function() return e[0] end,
		write = function() e[5] = 1 end,
		call = function() return e(1) end,
		meta = function() return setmetatable(e, {}) end,
	}) do
		if pcall(try) then found(name) end
	end
end)lua");
    std::vector<std::string> found;
    const lua::Fn probe{*lua_.require("probe")};
    minds.run(probe, [&](const std::string& what) { found.push_back(what); });
    EXPECT_EQ(fmt::format("{}", fmt::join(found, ", ")), "");
    EXPECT_TRUE(lua_.errors().empty()) << takeError();
}

TEST_F(LuaTest, ARowThatAScriptHasKeptHarmsNobody) {
    write("keep",
          "local kept = {}\nreturn { think = function(e) kept[#kept + 1] = e end,\n"
          "use = function() for _, e in ipairs(kept) do e.x = e.x + 1 end return #kept end }");
    const auto module = lua_.require("keep")->as<sol::table>();
    const lua::Fn think{module["think"]};
    const lua::Fn use{module["use"]};
    const auto new_batch = [&] { return std::make_unique<lua::Batch<Mind>>(lua_, MIND); };
    auto minds = new_batch();
    for (const usize count : {10, 5'000}) {
        minds->rows(count);
        minds->run(think);
    }
    minds.reset();
    for (int i = 0; i < 1'000; ++i) {
        lua_.collectGarbage(1ms);
    }
    EXPECT_EQ(use.call<int>(), 5'010);

    // The next batch with these rows gets the same memory, and it is clean.
    const usize before = lua_.heapSize();
    for (int i = 0; i < 20; ++i) {
        minds = new_batch();
        EXPECT_EQ(minds->rows(5'000)[7].x, 0.0F);
        minds->run(lua::Fn{eval("function(e) e.x = 3 end")});
    }
    EXPECT_LT(lua_.heapSize(), before + (10 * sizeof(Mind) * 5'000));
    const auto second = new_batch();
    EXPECT_NE(minds->rows(5'000).data(), second->rows(5'000).data());
}

TEST_F(LuaTest, BatchesWorkInsideOfEachOther) {
    lua::Batch<Mind> outer{lua_, MIND};
    lua::Batch<Mind> inner{lua_, MIND};
    const lua::Fn fail_twice{eval("function(e) if e.id > 0 then error('inner') end e.x = 1 end")};
    lua_.setGlobal("inner", [&] {
        const auto rows = inner.rows(3);
        rows[1].id = 1;
        inner.run(fail_twice);
        return rows[0].x + rows[1].x + rows[2].x;
    });
    const auto rows = outer.rows(4);
    rows[2].id = 2;
    outer.run(lua::Fn{eval("function(e) e.x = inner() if e.id == 2 then error('outer') end end")});
    EXPECT_EQ((std::array{rows[0].x, rows[1].x, rows[2].x, rows[3].x}), (std::array{2.0F, 2.0F, 0.0F, 2.0F}));
    EXPECT_EQ(lua_.errors().size(), 2U);

    // Without a function nothing happens, like for a Fn.
    outer.run(lua::Fn{});
    EXPECT_EQ(rows[0].x, 2.0F);
}

TEST_F(LuaTest, BatchesAtTheEndOfTheStack) {
    lua::Batch<Mind> minds{lua_, MIND};
    const lua::Fn think{eval("function(e) e.x = 1 end")};
    int runs = 0;
    lua_.setGlobal("run", [&] {
        const auto rows = minds.rows(3);
        minds.run(think);
        EXPECT_EQ(rows[2].x, 1.0F) << "Whoever is called has enough room for this";
        ++runs;
    });
    EXPECT_FALSE(eval<bool>("(function() local function deep() run() return 1 + deep() end return (pcall(deep)) end)()"));
    EXPECT_GT(runs, 100);

    // Nothing is left behind.
    const auto rows = minds.rows(2);
    minds.run(think);
    EXPECT_EQ(rows[1].x, 1.0F);
    EXPECT_TRUE(lua_.errors().empty()) << takeError();
}

TEST_F(LuaTest, BatchNeedsAllMembersInTheirOrder) {
    using Batch = lua::Batch<Mind>;
    GTEST_FLAG_SET(death_test_style, "threadsafe");
    EXPECT_DEATH((Batch{lua_, {{"id", &Mind::id}, {"y", &Mind::y}}}), "Mind has another member before \"y\" than the list");
    EXPECT_DEATH((Batch{lua_, {{"id", &Mind::id}, {"x", &Mind::x}}}), "the last members of Mind are not in the list");
}
