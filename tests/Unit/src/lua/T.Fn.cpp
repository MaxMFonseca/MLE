#include "LuaTest.h"

TEST_F(LuaTest, FnPassesArgumentsAndReturnsTheValue) {
    const lua::Fn add{eval("function(a, b) return a + b end")};
    EXPECT_EQ(add.call<int>(2, 3), 5);
    EXPECT_TRUE(add.call(2, 3).has_value());
}

TEST_F(LuaTest, FnReportsAnErrorWithTheStack) {
    write("enemy", "local M = {}\nfunction M.hit(enemy)\n  enemy.hp = enemy.hp - 1\nend\nreturn M");
    const auto module = lua_.require("enemy")->as<sol::table>();
    const lua::Fn hit{module["hit"]};
    EXPECT_EQ(hit.call(sol::nil).error(), Result::LUA_ERROR);
    ASSERT_EQ(lua_.errors().size(), 1U);
    EXPECT_TRUE(lua_.errors()[0].starts_with("enemy.lua:3: attempt to index local 'enemy' (a nil value)\nstack traceback:"));
    EXPECT_EQ(hit.where(), "enemy.lua:2");
}

/// LuaJIT forgets a function that ends with "return other()".
TEST_F(LuaTest, FnKnowsItsPlaceWhenLuaHasForgottenIt) {
    write("f", "\nreturn function(v)\n  return v:dot(5)\nend");
    const lua::Fn fn{*lua_.require("f")};
    EXPECT_FALSE(fn.call(vec2f{1.0F}).has_value());
    EXPECT_EQ(takeError(), "f.lua:2: argument 2 of this function cannot be 5, it takes (Vec2f, Vec2f)");
}

/// Like a button that closes its menu, and an event that gets another listener while it runs
TEST_F(LuaTest, AFunctionMayEndTheLifeOfItsFn) {
    std::vector<lua::Fn> listeners;
    lua_.setGlobal("close", [&] { listeners.clear(); });
    lua_.setGlobal("listen", [&](const sol::object& function) { listeners.emplace_back(function); });
    for (const auto* code : {"function() close() return 5 end", "function() for i = 1, 100 do listen(print) end return 5 end"}) {
        listeners.assign(1, lua::Fn{eval(code)});
        listeners.shrink_to_fit();
        EXPECT_EQ(listeners[0].call<int>(), 5) << code;
    }
    write("menu", "return function() close() local x = nil + 1 end");
    listeners.assign(1, lua::Fn{*lua_.require("menu")});
    EXPECT_FALSE(listeners[0].call().has_value());
    EXPECT_EQ(takeError(), "menu.lua:1: attempt to perform arithmetic on a nil value");
}

TEST_F(LuaTest, WhatTheGameGivesToLuaIsAFunction) {
    lua_.setGlobal("damage", [](f32 /*amount*/) {});
    EXPECT_EQ(eval<std::string>("type(damage)"), "function");
    EXPECT_TRUE(lua::to<lua::Fn>(eval("damage")).has_value());
    EXPECT_FALSE(lua_.run("damage('ten')").has_value());
    EXPECT_EQ(takeError(), "console:1: argument 1 of damage cannot be \"ten\", it takes (number)");
}

TEST_F(LuaTest, FnReportsAWrongReturnValue) {
    write("f", "return function() return 'many' end");
    const lua::Fn fn{*lua_.require("f")};
    EXPECT_EQ(fn.call<int>().error(), Result::LUA_ERROR);
    EXPECT_EQ(takeError(), "f.lua:1: this function returns the wrong value: expected a whole number, got \"many\"");
    const lua::Fn nothing{eval("function() end")};
    EXPECT_EQ(nothing.call<int>().error(), Result::LUA_ERROR);
    EXPECT_TRUE(takeError().ends_with("expected a whole number, got nil"));
}

TEST_F(LuaTest, AnEmptyFnDoesNothingQuietly) {
    for (const auto& fn : {lua::Fn{}, lua::Fn{sol::object{}}, lua::Fn{eval("nil")}, lua::Fn{eval("12")}}) {
        EXPECT_FALSE(fn);
        EXPECT_EQ(fn.call().error(), Result::NOT_FOUND);
    }
    EXPECT_TRUE(lua_.errors().empty());
}

TEST_F(LuaTest, FnFromACoroutineWorksAfterTheCoroutineIsGone) {
    std::vector<lua::Fn> kept;
    lua_.setGlobal("keep", [&](const sol::object& fn) { kept.emplace_back(fn); });
    eval("coroutine.wrap(function() local n = 40 keep(function() n = n + 1 return n end) end)()");
    for (int i = 0; i < 100; ++i) {
        lua_.collectGarbage(100us);
    }
    ASSERT_EQ(kept.size(), 1U);
    EXPECT_EQ(kept[0].call<int>(), 41);
    EXPECT_EQ(kept[0].call<int>(), 42);
}

TEST_F(LuaTest, CppMayCallLuaWhileACoroutineRuns) {
    const lua::Fn twice{eval("function(x) return x * 2 end")};
    lua_.setGlobal("twice_in_cpp", [&](int x) { return twice.call<int>(x).value_or(-1); });
    EXPECT_EQ(eval<int>("coroutine.wrap(function() local a = twice_in_cpp(4) coroutine.yield() return a end)() or twice_in_cpp(5)"), 10);
    write("co",
          "local co = coroutine.create(function(x)\n while true do x = coroutine.yield(twice_in_cpp(x)) end end)\n"
          "local sum = 0 for i = 1, 100 do local _, v = coroutine.resume(co, i) sum = sum + v end return sum");
    EXPECT_EQ(lua_.require("co")->as<int>(), 10100);
}
