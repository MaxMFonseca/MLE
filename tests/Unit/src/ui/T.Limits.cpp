#include <gtest/gtest.h>
#include <spdlog/fmt/fmt.h>

#include <cmath>
#include <random>
#include <sol/sol.hpp>
#include <string>
#include <string_view>
#include <tuple>

#include "UITest.h"
#include "mle/ui/Keys.h"
#include "mle/ui/Tree.h"
#include "mle/ui/UI.h"
#include "mle/utils/Types.h"

namespace {
/// Whatever a script does, there is a message and the game goes on.
class LimitsTest : public UITest {
  protected:
    static bool isEverythingFinite() {
        const auto& tree = UI::i().tree_;
        for (u32 n = 1; n < tree.size(); ++n) {
            if (tree[n].birth == 0) {
                continue;
            }
            const auto box = ui::boxOf(tree, n, UI::i().screen());
            if (!std::isfinite(box.pos.x + box.pos.y + box.size.x + box.size.y) || box.size.x < 0.0F || box.size.y < 0.0F) {
                return false;
            }
        }
        return true;
    }
};

// A table with random keys and values of all kinds
constexpr std::string_view NONSENSE = R"(local keys = require("test/keys")
local random, pick = math.random, function(list) return list[math.random(#list)] end
local strings = { "", "50%", "-50%", "999999999999%", "nan%", "rest", "fit", "red500", "red500/50", "#12345", "row", "x", "free", "fill", "top", "cursor", "\255\254", "a\0b",
	("ab "):rep(300), "<red500>", "<<", "</>", "<key:x>", "<b><b>x", "test/page", "\n\n\n", "\226\128\166", "icons/x.png", "test" }
local numbers = { 0, -1, 1, 0.5, 3, 17, 1e9, -1e9, 1e300, -1e300, 1e-300, math.huge, -math.huge, 0/0, 2^53, 65536 }
local mine = {}

local thing, value
local handlers = {
	function(...) return ... end,
	function() live.seed = live.seed + 10000 end,
	function() ui.close() end,
	function() ui.open(pick(strings)) end,
	function() ui.close() ui.open("test/page", value(0)) end,
	function() error(value(0)) end,
	function() live[pick(strings)] = value(0) end,
}
function value(depth)
	local kind = random(12)
	if kind <= 3 then return pick(numbers) end
	if kind <= 6 then return pick(strings) end
	if kind == 7 then return random(2) == 1 end
	if kind == 8 then return pick(handlers) end
	if kind == 9 then return Color("#112233") end
	if kind == 10 then return coroutine.create(print) end
	return depth < 4 and thing(depth + 1) or nil
end
local Inner = ui.component({ text = "a", on_click = false, value = 5 }, function(o)
	local self = ui.state{ a = 1 }
	return random(4) > 1 and { text = o.text, type(o.value) == "table" and o.value or nil } or value(2)
end)
function thing(depth)
	local t = {}
	for _ = 1, random(0, 5) do t[random(9) > 1 and pick(keys) or value(9)] = value(depth) end
	for i = 1, random(0, 3) do t[i] = random(5) > 1 and value(depth) or nil end
	local kind = random(20)
	if kind == 1 then t[random(3)] = t end
	if kind == 2 then t[1] = ui.each(value(depth), function(item) return value(depth + 1) end) end
	if kind == 3 then t.style = t end
	if kind <= 6 then return Inner(t) end
	if kind == 7 then mine[#mine + 1] = t end
	if kind == 8 and #mine > 0 then return pick(mine) end
	if kind == 9 then return setmetatable(t, pick({ {}, { __metatable = false }, { __metatable = true }, { __metatable = "x" }, { __index = strings } })) end
	return t
end
return ui.component(function()
	math.randomseed(live.seed)
	return random(20) > 1 and thing(0) or value(0)
end)
)";
}  // namespace

TEST_F(LimitsTest, Nonsense) {
    write("test/keys.lua", fmt::format("return {{ \"{}\", \"colour\", \"time\", \"on\", \"id\" }}", fmt::join(ui::Keys::names(), "\", \"")));
    start();
    eval("live.seed = 0");
    screen(NONSENSE);
    const auto check = [&](int seed) {
        const auto said = takeMessages();
        ASSERT_FALSE(said.contains("attempt to") || said.contains("Core.lua") || said.contains("overflow")) << seed << ": " << said;
        ASSERT_TRUE(isEverythingFinite()) << seed;
    };
    std::mt19937 random{1};  // NOLINT(bugprone-random-generator-seed) Every run is the same.
    for (int seed = 1; seed <= 1'500; ++seed) {
        run(fmt::format("live.seed = {}", seed));
        ASSERT_NO_FATAL_FAILURE(check(seed));
        if (const auto& tree = UI::i().tree_; tree.count() > 0) {
            for (const auto* key : {"on_click", "on_hover", "on_back", "on_change", "accepts", "tooltip"}) {
                if (const u32 node = random() % tree.size(); tree[node].birth != 0) {
                    TestUI::send(node, key, "a", true);
                }
            }
            test_->wait(0.01F);
            ASSERT_NO_FATAL_FAILURE(check(seed));
        }
        if (seed % 10 == 0) {
            UI::i().core_->forgetMistakes();
            std::ignore = TestUI::misfits();
            screens_.clear();
            screens_.push_back(UI::i().open("test/page"));
        }
    }
}

TEST_F(LimitsTest, ElementsInThemselves) {
    constexpr std::string_view TOO_DEEP = "more than 200 elements are in each other. Is one of them in itself?";
    screen("local e = { name = \"e\", { text = \"a\" } } e[2], e[3] = e, e\nreturn ui.component(function() return e end)");
    EXPECT_TRUE(takeMessages().contains(TOO_DEEP));
    EXPECT_LT(UI::i().tree_.count(), 1'000U);
    screen("local A A = ui.component(function() return { A{}, A{} } end)\nreturn A");
    EXPECT_TRUE(takeMessages().contains(TOO_DEEP));
    screen("local A A = ui.component(function() return A{} end)\nreturn A");
    EXPECT_TRUE(takeMessages().contains(TOO_DEEP));
    screen("local list = ui.each{} list[1], list[2] = list, list\nreturn ui.component(function() return { list } end)");
    EXPECT_TRUE(takeMessages().contains(TOO_DEEP));
    eval("live.deep = true");
    screen(R"(local A A = ui.component(function() return { { name = "text", text = live.deep and "deep" or "fine" }, live.deep and A{} } end)
return ui.component(function() return { A{} } end)
)");
    EXPECT_TRUE(takeMessages().contains(TOO_DEEP));
    run("live.deep = false");
    EXPECT_EQ(test_->text("text"), "fine");
    EXPECT_EQ(UI::i().tree_.count(), 3U);
    screen("return ui.component(function() return { name = \"x\", text = \"right again\" } end)");
    EXPECT_EQ(messages(), "");
    EXPECT_EQ(test_->text("x"), "right again");

    world_.mod("m", "test/page.patch.lua", "ui.patch(require(\"test/page\"), \"b\", function(b) b.text = \"patched\" end)");
    screen("local e = { name = \"e\", { name = \"b\", text = \"b\" } } e[2], e[3] = e, e\nreturn ui.component(function() return e end)");
    EXPECT_TRUE(takeMessages().contains(TOO_DEEP));
}

TEST_F(LimitsTest, ValuesInThemselves) {
    start();
    eval("function graph() local all = {} for i = 1, 50 do all[i] = {} end for _, t in ipairs(all) do for i = 1, 50 do t[i] = all[i] end end return all end");
    eval("live.graph = graph() live.same = 0");
    screen(R"(local Inner = ui.component({ value = false }, function(o)
	local self = ui.state{ value = o.value }
	return { name = "inner", text = "a", on_click = function() self.value = graph() end }
end)
return ui.component(function()
	return { name = "x", scroll = "y", scroll_reset = live.graph, view = "none", view_data = live.graph, drag = live.graph,
		flash = { background = "red500", time = 1, on = live.graph }, Inner{ value = live.graph } }
end)
)");
    EXPECT_EQ(messages(), "");
    run("live.graph = live.graph");
    run("live.graph = graph()");
    test_->click("inner");
    test_->wait(1.1F);  // The engine looks whether everything is right.
    EXPECT_EQ(messages(), "");
    screen("return ui.component(function() return { name = \"x\", text = live.graph, width = live.graph } end)");
    EXPECT_EQ(takeMessages(),
              "test/page.lua:1: test/page > x: \"text\" expects a text or a number, not a table\n"
              "test/page.lua:1: test/page > x: \"width\" expects a number, \"50%\", \"rest\" or \"fit\", not a table\n");
}

TEST_F(LimitsTest, WhatIsGoneLeavesTheMemory) {
    write("test/page.lua", R"(local row = ui.component({ item = ui.needed }, function(o)
	local self = ui.state{ open = false }
	return { text = live.x + cvars["ui.scale"] + G.answer(), on_click = function() self.open = true end }
end)
return ui.component(function() return { ui.each(live.list, row) } end)
)");
    start();
    test_->function("answer", [] { return 5; });
    eval("local list = {} for i = 1, 200 do list[i] = { id = i } end live.list = list live.x = 1");
    const auto show_often = [&](int times) {
        for (int i = 0; i < times; ++i) {
            test_->open("test/page");
            test_->screens_.clear();
        }
        lua_gc(test_->lua().state(), LUA_GCCOLLECT, 0);
        return test_->lua().heapSize();
    };
    const usize before = show_often(10);
    const u32 size = UI::i().tree_.size();
    EXPECT_LT(show_often(50), before + 300'000);  // 10,000 rows would be some MB.
    EXPECT_EQ(UI::i().tree_.size(), size);
    EXPECT_EQ(messages(), "");
}

TEST_F(LimitsTest, ManyElementsAndLongTexts) {
    start();
    eval("local list = {} for i = 1, 5000 do list[i] = { id = i } end live.list = list");
    screen(R"(return ui.component(function()
	return { name = "page", scroll = "y", height = 500, ui.each(live.list, function(item) return { name = item.id, text = item.id } end),
		{ name = "long", width = 300, text = ("x "):rep(50000) }, { name = "word", width = 300, text = ("x"):rep(100000) } }
end)
)");
    EXPECT_EQ(messages(), "");
    EXPECT_EQ(UI::i().tree_.count(), 5'003U);
    EXPECT_EQ(test_->text("page/5000"), "5000");
    EXPECT_GT(test_->rect("word").size().y, 50'000.0F);
    EXPECT_EQ(test_->rect("page").size().y, 500.0F);
}
