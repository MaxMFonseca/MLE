#include <gtest/gtest.h>
#include <spdlog/fmt/fmt.h>

#include <algorithm>
#include <limits>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include "UITest.h"
#include "mle/core/Allocations.h"
#include "mle/core/Console.h"
#include "mle/ui/UI.h"
#include "mle/utils/Types.h"

namespace {
struct Item {
    std::string id;
    int count = 0;
};

class DataTest : public UITest {
  protected:
    void SetUp() override {
        write("test/runs.lua", R"(local runs = { names = {} }
function runs.add(name) runs.names[name] = (runs.names[name] or 0) + 1 end
function runs.take()
	local list = {}
	for name, count in pairs(runs.names) do list[#list + 1] = name .. " " .. count end
	table.sort(list)
	runs.names = {}
	return table.concat(list, ", ")
end
return runs
)");
    }

    /// What is in the function of the page, behind `local runs = require("test/runs")`
    void page(const std::string& before, const std::string& inside) {
        screen(fmt::format("local runs = require(\"test/runs\")\n{}\nreturn ui.component(function()\nruns.add(\"page\")\n{}\nend)\n", before, inside));
    }
    /// How often each component has run since the last time, like "page 1, row 2"
    std::string runs() {
        test_->wait(0.01F);
        const auto text = eval("require('test/runs').take()");
        return text.substr(1, text.size() - 2);
    }
    static void set(const std::vector<Item>& items) {
        UI::i().set("items", items, [](lua::TableWriter& w, const Item& item) {
            w.put("id", item.id);
            w.put("count", item.count);
        });
    }
};
}  // namespace

TEST_F(DataTest, AComponentRunsWhenAValueThatItHasReadIsAnotherOne) {
    start();
    const auto health = [](f64 value) {
        UI::i().set("health", [&](lua::TableWriter& w) {
            w.put("value", value);
            w.put("max", 100);
        });
    };
    health(5);
    UI::i().set("gold", 1);
    UI::i().set("other", 1);
    page("local inner = ui.component(function() runs.add(\"inner\") return { name = \"gold\", text = live.gold } end)",
         "return { inner{}, { name = \"health\", text = live.health.value + live.health.value } }");
    EXPECT_EQ(runs(), "inner 1, page 1");
    UI::i().set("gold", 1);
    health(5);
    UI::i().set("other", 2);
    EXPECT_EQ(runs(), "") << "nothing that they have read is another one";
    health(6);
    EXPECT_EQ(runs(), "page 1") << "read twice";
    EXPECT_EQ(test_->text("health"), "12");
    UI::i().set("gold", 2);
    EXPECT_EQ(runs(), "inner 1");
    EXPECT_EQ(test_->text("gold"), "2");
    UI::i().set("gold", 3);
    health(7);
    EXPECT_EQ(runs(), "inner 1, page 1") << "each one once";
    health(std::numeric_limits<f64>::quiet_NaN());
    EXPECT_EQ(runs(), "page 1");
    health(std::numeric_limits<f64>::quiet_NaN());
    EXPECT_EQ(runs(), "") << "NaN is the same as NaN";
}

TEST_F(DataTest, TheSameForValuesOfScripts) {
    start();
    eval("live.page = \"map\"");
    page("", "return { name = \"x\", text = live.page, on_click = function() live.page = \"relics\" live.page = \"skills\" end }");
    EXPECT_EQ(runs(), "page 1");
    test_->click("x");
    EXPECT_EQ(runs(), "page 1");
    EXPECT_EQ(test_->text("x"), "skills");
    eval("live.page = \"skills\"");
    EXPECT_EQ(runs(), "");
    eval("live.page = 0/0");
    EXPECT_EQ(runs(), "page 1");
    eval("live.page = 0/0");
    EXPECT_EQ(runs(), "");
}

TEST_F(DataTest, WhatWasReadInAnEarlierRunDoesNotCount) {
    start();
    eval("live.is_open = true live.gold = 1");
    page("", "return { name = \"x\", text = live.is_open and live.gold or \"closed\" }");
    runs();
    eval("live.gold = 2");
    EXPECT_EQ(runs(), "page 1");
    eval("live.is_open = false");
    EXPECT_EQ(runs(), "page 1");
    eval("live.gold = 3");
    EXPECT_EQ(runs(), "");
}

TEST_F(DataTest, NobodySeesOneNewAndOneOldValue) {
    start();
    eval("live.a = 1 live.b = 1");
    page(R"(local inner = ui.component({ a = 0 }, function(o)
	runs.add("inner")
	if o.a ~= live.a or live.a ~= live.b then runs.add("mixed") end
	return {}
end))",
         "return { inner{ a = live.a } }");
    EXPECT_EQ(runs(), "inner 1, page 1");
    eval("live.b = 2 live.a = 2");
    EXPECT_EQ(runs(), "inner 1, page 1") << "the inner one runs once, although it reads the values and gets one";
}

TEST_F(DataTest, WhatIsGoneDoesNotRunAnyMore) {
    start();
    eval("live.is_open = true live.gold = 1");
    page("local inner = ui.component(function() runs.add(\"inner\") return { name = \"inner\", text = live.gold } end)", "return { live.is_open and inner{} }");
    runs();
    eval("live.gold = 2 live.is_open = false");
    EXPECT_EQ(runs(), "page 1");
    EXPECT_FALSE(test_->has("inner"));
    eval("live.gold = 3");
    EXPECT_EQ(runs(), "");
    eval("live.is_open = true");
    EXPECT_EQ(runs(), "inner 1, page 1");
    EXPECT_EQ(test_->text("inner"), "3");
}

TEST_F(DataTest, OptionsAreTheSameWhenTheyAreTheVerySameValues) {
    start();
    eval("live.n = 1 live.list = { 1 }");
    page(R"(local inner = ui.component({ value = false }, function(o) runs.add("inner") return {} end)
local fixed = function() end)",
         "return { inner{ value = live.n > 1 }, inner{ value = live.list }, inner{ value = fixed }, inner{ width = live.n } }");
    EXPECT_EQ(runs(), "inner 4, page 1");
    eval("live.n = 0");
    EXPECT_EQ(runs(), "inner 1, page 1") << "a key of the element goes through it too";
    eval("live.n = 2");
    EXPECT_EQ(runs(), "inner 2, page 1");
    eval("live.list = { 1 }");
    EXPECT_EQ(runs(), "inner 1, page 1") << "another table is another value";
}

TEST_F(DataTest, State) {
    page("", R"(local self = ui.state{ count = 0, list = {} }
return { name = "x", text = self.count,
	{ name = "twice", width = 20, height = 20, on_click = function() self.count = self.count + 1 self.count = self.count + 1 end },
	{ name = "same", width = 20, height = 20, on_click = function() self.count = self.count end },
	{ name = "table", width = 20, height = 20, on_click = function() self.list = self.list end },
})");
    EXPECT_EQ(runs(), "page 1");
    test_->click("twice");
    EXPECT_EQ(runs(), "page 1");
    test_->click("same");
    EXPECT_EQ(runs(), "");
    test_->click("table");
    EXPECT_EQ(runs(), "page 1") << "nobody knows what is different in a table";
}

TEST_F(DataTest, TheStateOfAnotherComponent) {
    page(
        R"(local inner = ui.component({ of = ui.needed }, function(o) runs.add("inner") return { name = "inner", text = o.of.open and "open" or "closed" } end))",
        R"(local self = ui.state{ open = false, other = false }
return {
	{ name = "open", width = 20, height = 20, on_click = function() self.open = true end }, { name = "other", width = 20, height = 20, on_click = function() self.other = true end },
	inner{ of = self },
})");
    EXPECT_EQ(runs(), "inner 1, page 1");
    test_->click("open");
    EXPECT_EQ(runs(), "inner 1, page 1");
    EXPECT_EQ(test_->text("inner"), "open");
    test_->click("other");
    EXPECT_EQ(runs(), "page 1");
}

TEST_F(DataTest, ARowRunsWhenItsItemIsAnotherOne) {
    start();
    std::vector<Item> items(50);
    for (int i = 0; i < 50; ++i) {
        items[i] = {.id = fmt::format("item{}", i), .count = i};
    }
    set(items);
    page("local row = ui.component({ item = ui.needed }, function(o) runs.add(\"row\") return { text = o.item.count } end)",
         "return { scroll = \"y\", height = 500, ui.each(live.items, row) }");
    EXPECT_EQ(runs(), "page 1, row 50");
    set(items);
    EXPECT_EQ(runs(), "");
    items[7].count = 100;
    set(items);
    EXPECT_EQ(runs(), "page 1, row 1");
    EXPECT_EQ(test_->text("item7"), "100");
    items.insert(items.begin() + 3, Item{.id = "new", .count = 5});
    set(items);
    EXPECT_EQ(runs(), "page 1, row 1");
    items.erase(items.begin());
    set(items);
    EXPECT_EQ(runs(), "page 1");
    std::ranges::reverse(items);
    set(items);
    EXPECT_EQ(runs(), "page 1");
    EXPECT_EQ(test_->rect("item49").pos().y, 0.0F);
    EXPECT_EQ(test_->text("new"), "5");
    EXPECT_EQ(messages(), "");
}

TEST_F(DataTest, Settings) {
    start();
    page("", "return { name = \"x\", text = cvars[\"ui.scale\"], width = cvars.info(\"ui.scale\").max * 10 }");
    EXPECT_EQ(runs(), "page 1");
    eval("cvars[\"ui.scale\"] = 1.2");
    EXPECT_EQ(runs(), "page 1");
    EXPECT_EQ(test_->text("x"), "1.2");
    std::ignore = Console::i().run("ui.scale 0.8");
    EXPECT_EQ(runs(), "page 1") << "in the terminal";
    EXPECT_EQ(test_->text("x"), "0.8");
    eval("cvars[\"ui.scale\"] = 0.8 cvars[\"ui.hud_margin\"] = 0.05");
    EXPECT_EQ(runs(), "");
    eval("cvars[\"ui.scale\"] = 5");
    EXPECT_EQ(test_->text("x"), "0.8") << "it is refused";
    eval("cvars.reset(\"ui.scale\")");
    EXPECT_EQ(runs(), "page 1");
}

/// The console tells about a change only in the next turn of the main loop. Whoever runs until then has the new value, and the others must not be
/// forgotten.
TEST_F(DataTest, ASettingIsAnotherOneForEverybody) {
    start();
    eval("live.more = 1");
    page(
        "local first = ui.component(function() return { name = \"first\", text = cvars[\"ui.scale\"] } end)\n"
        "local second = ui.component(function() return { name = \"second\", text = live.more .. \" \" .. cvars[\"ui.scale\"] } end)",
        "return { first{}, second{} }");
    std::ignore = UI::i().scale_.set(1.2F);
    eval("live.more = 2");
    UI::i().update(0.01F);
    EXPECT_EQ(test_->text("second"), "2 1.2");
    test_->wait(0.01F);
    EXPECT_EQ(test_->text("first"), "1.2");
}

TEST_F(DataTest, AHandlerSeesWhatIsTrueNow) {
    start();
    UI::i().set("gold", 5);
    page("", "local gold = live.gold return { name = \"x\", width = 20, height = 20, on_click = function() live.seen = gold end }");
    UI::i().set("gold", 6);
    test_->click("x");
    EXPECT_EQ(eval("live.seen"), "6");
}

TEST_F(DataTest, AnswersOfTheGameAreAskedAgainAfterAHandler) {
    start();
    int gold = 5;
    test_->function("gold", [&] { return gold; });
    test_->function("buy", [&] { --gold; });
    page("local shop = ui.component(function() runs.add(\"shop\") return { name = \"gold\", text = G.gold() } end)",
         "return { { name = \"buy\", width = 20, height = 20, on_click = G.buy }, shop{} }");
    EXPECT_EQ(runs(), "page 1, shop 1");
    test_->click("buy");
    EXPECT_EQ(runs(), "shop 1");
    EXPECT_EQ(test_->text("gold"), "4");
    EXPECT_EQ(messages(), "");
}

TEST_F(DataTest, AFunctionThatAFileHasKeptCallsTheOneOfTheNextGame) {
    start();
    const auto play = [&](std::string_view answer) {  // Every layer of a game gets a new G.
        test_->lua().setGlobal("G", sol::nil);
        eval(fmt::format("G = {{ gold = function() return \"{}\" end, window = {{ width = function() return \"{}\" end }} }}", answer, answer));
    };
    play("first");
    page("local gold, window = G.gold, G.window", "return { { name = \"x\", text = gold() .. window.width() } }");
    EXPECT_EQ(test_->text("x"), "firstfirst");
    play("second");
    UI::i().runAll();
    test_->wait(0.01F);
    EXPECT_EQ(test_->text("x"), "secondsecond");
    EXPECT_EQ(messages(), "");
    eval("G = {}");
    UI::i().runAll();
    test_->wait(0.01F);
    EXPECT_EQ(messages(), "test/page.lua:5: test/page: there is no function \"gold\" in this game any more\n");
}

TEST_F(DataTest, NoScriptTakesAnythingAwayFromTheOthers) {
    start();
    test_->function("gold", [] { return 5; });
    eval("live.x = 1");  // The core sees G in the next call.
    UI::i().update(0.0F);
    for (const auto* name : {"ui", "live", "cvars", "G"}) {
        EXPECT_EQ(eval(fmt::format("getmetatable({})", name)), "false") << name;
        EXPECT_EQ(eval(fmt::format("pcall(setmetatable, {}, {{}})", name)), "false") << name;
    }
    EXPECT_EQ(eval("live.x + G.gold()"), "6");
}

TEST_F(DataTest, AScriptMayPutItsOwnFunctionsInFrontOfThoseOfTheGame) {
    start();
    test_->function("first", [] { return "first"; });
    eval("G = setmetatable({ second = function() return \"second\" end }, { __index = G })");
    page("", "return { name = \"x\", text = G.first() .. \" and \" .. G.second() .. tostring(G.third) }");
    EXPECT_EQ(test_->text("x"), "first and secondnil");
    EXPECT_EQ(messages(), "");
}

TEST_F(DataTest, NothingIsAllocatedWhenNothingChanges) {
    start();
    std::vector<Item> items(20);
    const auto update = [&] {
        UI::i().set("health", [](lua::TableWriter& w) {
            w.put("value", 5);
            w.put("name", "a text that is too long for the short ones");
        });
        UI::i().set("gold", 5);
        set(items);
        UI::i().update(0.001F);
    };
    for (usize i = 0; i < items.size(); ++i) {
        items[i].id = fmt::format("an id that is too long for the short ones {}", i);
    }
    update();
    page("local row = ui.component({ item = ui.needed }, function(o) return { text = o.item.id } end)",
         "return { { text = live.health.name .. live.gold }, ui.each(live.items, row) }");
    for (int i = 0; i < 300; ++i) {
        update();  // LuaJIT compiles what runs often, and that needs memory.
    }
    const u32 before = threadAllocations();
    const usize heap = test_->lua().heapSize();
    for (int i = 0; i < 300; ++i) {
        update();
    }
    EXPECT_EQ(threadAllocations(), before);
    EXPECT_EQ(test_->lua().heapSize(), heap);
}

TEST_F(DataTest, EveryRowHasAStateOfItsOwn) {
    page(
        "local FIRST = { count = 0 }\n"
        "local row = ui.component({ item = ui.needed }, function(o) local self = ui.state(FIRST)\n"
        "return { name = o.item, text = self.count, on_click = function() self.count = self.count + 1 end } end)",
        "return { ui.each({ \"a\", \"b\" }, row) }");
    test_->click("a");
    test_->click("b");
    test_->click("b");
    EXPECT_EQ(test_->text("a"), "1") << "although all have the same table with the first values";
    EXPECT_EQ(test_->text("b"), "2");
}

TEST_F(DataTest, WhatCanBeDraggedMayStopThat) {
    start();
    eval("live.free = true");
    page("", "return { name = \"x\", drag = live.free and { id = 1 } }");
    const auto can_drag = [&] { return UI::i().tree_[TestUI::find("x")].spec.handlers.any(ui::HandlerFlagBits::DRAG); };
    EXPECT_TRUE(can_drag());
    run("live.free = false");
    EXPECT_FALSE(can_drag());
    run("live.free = true");
    EXPECT_TRUE(can_drag());
}

TEST_F(DataTest, AnswersOfTheEngineAreAskedAgainAfterASettingHasChanged) {
    start();
    int conflicts = 0;
    test_->function("conflicts", [&] { return conflicts; });
    page(
        "local a = ui.component(function() runs.add(\"a\") return { text = cvars[\"ui.scale\"] } end)\n"
        "local b = ui.component(function() runs.add(\"b\") return { name = \"b\", text = G.conflicts() } end)",
        "return { a{}, b{} }");
    std::ignore = runs();
    conflicts = 1;
    ASSERT_EQ(UI::i().scale_.set(1.5F), Result::OK);  // Not by a handler, like a key that the player has pressed for an action
    EXPECT_EQ(runs(), "a 1, b 1");
    EXPECT_EQ(test_->text("b"), "1");
}

TEST_F(DataTest, NothingIsAllocatedWhileAPageIsOpenAndSomethingMoves) {
    screen(R"(return ui.component(function()
	return {
		modal = "black/50", width = 500, height = 300, gap = 10, on_back = function() end,
		{ name = "one", first = true, text = "one", tooltip = "a text that is too long for the short ones", hover = { color = "red500" }, on_click = function() end },
		{ width = 100, height = 20, background = "slate500", loop = { opacity = 0 } },
		{ width = "rest", height = "rest", scroll = "y", ui.each({ 1, 2, 3, 4, 5, 6, 7, 8 }, function(i) return { text = "row " .. i, width = "rest", height = 60, on_click = function() end } end) },
	}
end))");
    std::ignore = UI::i().check_.set(false);  // It runs everything again.
    test_->point("one");
    test_->wait(1.0F);
    EXPECT_TRUE(UI::i().moving());
    EXPECT_NE(UI::i().tooltip_->element().birth, 0U);
    for (int i = 0; i < 300; ++i) {
        turn();
    }
    const u32 before = threadAllocations();
    const usize heap = test_->lua().heapSize();
    for (int i = 0; i < 300; ++i) {
        turn();
    }
    EXPECT_EQ(threadAllocations(), before);
    EXPECT_EQ(test_->lua().heapSize(), heap);
    EXPECT_EQ(messages(), "");
}
