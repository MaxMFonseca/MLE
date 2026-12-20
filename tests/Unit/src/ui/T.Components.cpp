#include <gtest/gtest.h>
#include <spdlog/fmt/fmt.h>

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

#include "UITest.h"
#include "mle/ui/Spec.h"
#include "mle/ui/Tree.h"
#include "mle/ui/UI.h"
#include "mle/utils/Types.h"

namespace {
class ComponentsTest : public UITest {
  protected:
    /// What is known of an element
    static ui::Node& node(std::string_view name) { return UI::i().tree_[TestUI::find(name)]; }
    /// The names of the elements in this one, from the first to the last. An element without a name is a "-".
    static std::string children(std::string_view name) {
        const auto path_of = [](u32 n) { return UI::i().core_->call<std::string>("path", n).value_or(""); };
        const auto& tree = UI::i().tree_;
        const u32 parent = TestUI::find(name);
        const auto way = path_of(parent);
        std::string names;
        for (u32 n = tree[parent].first; n != ui::NONE; n = tree[n].next) {
            const auto path = path_of(n);
            names += fmt::format("{}{}", names.empty() ? "" : " ", path == way ? "-" : path.substr(way.size() + 3));
        }
        return names;
    }
};
}  // namespace

TEST_F(ComponentsTest, WhatTheCallerSaysWins) {
    screen(R"(local inner = ui.component(function() return {
	name = "x", width = 1, height = 1, border = 1, radius = 1, gap = 1, hover = { x = 1, y = 1 },
	style = { width = 9, shadow = 9 },
} end)
local outer = ui.component(function() return inner{ style = { height = 2, border = 2, outline = 2 }, border = 3, radius = 3, hover = { x = 5 } } end)
return ui.component(function() return { outer{ style = { radius = 4, width = "rest" }, gap = 5, tooltip = "yes" } } end)
)");
    const auto& spec = node("x").spec;
    EXPECT_EQ(spec.look.shadow, 9.0F) << "the style of the element";
    EXPECT_EQ(spec.place.size[1].value, 2.0F) << "the style of the inner one";
    EXPECT_EQ(spec.look.border, 3.0F) << "its key";
    EXPECT_EQ(spec.look.radius, 4.0F) << "the style of the outer one";
    EXPECT_EQ(spec.place.gap, 5.0F) << "its key";
    EXPECT_EQ(spec.look.outline, 2.0F);
    EXPECT_EQ(spec.place.size[0].kind, ui::Size::Kind::REST);
    EXPECT_TRUE(spec.handlers.any(ui::HandlerFlagBits::TOOLTIP));
    ASSERT_EQ(spec.changes.size(), 1U);
    EXPECT_EQ(spec.changes[0].look.shift, (vec2f{5, 0})) << "a table is replaced as a whole";
    EXPECT_EQ(messages(), "");
}

TEST_F(ComponentsTest, WhatIsFalseLetsTheOtherOneThrough) {
    screen(R"(local inner = ui.component(function() return {
	name = "x", border = 1, style = { radius = 2 }, radius = false, on_click = function() live.clicked = true end,
} end)
return ui.component(function() return { inner{ border = false, text = "a", on_click = false } } end)
)");
    EXPECT_EQ(node("x").spec.look.border, 1.0F);
    EXPECT_EQ(node("x").spec.look.radius, 2.0F);
    test_->click("x");
    EXPECT_EQ(eval("live.clicked"), "true");
}

TEST_F(ComponentsTest, OptionsHaveDefaults) {
    screen(R"(local show = ui.component({ text = "none", count = 5, on = true, off = false, must = ui.needed }, function(o)
	return { text = ("%s %s %s %s %s"):format(o.text, o.count, tostring(o.on), tostring(o.off), tostring(o.must)) }
end)
return ui.component(function() return {
	show{ name = "none", must = 1 },
	show{ name = "false", text = false, count = false, on = false, off = true, must = false },
	show{ name = "given", text = "a", count = 0, on = true, must = "b" },
} end)
)");
    EXPECT_EQ(test_->text("none"), "none 5 true false 1");
    EXPECT_EQ(test_->text("false"), "none 5 false true false");
    EXPECT_EQ(test_->text("given"), "a 0 true false b");
    EXPECT_EQ(messages(), "");
}

TEST_F(ComponentsTest, AComponentIsTheTableOfItsOptions) {
    write("ui/bar.lua", "return ui.component({ before = \"\", value = ui.needed }, function(o) return { text = o.before .. o.value } end)");
    screen("return ui.component(function() return { require(\"ui/bar\"){ name = \"x\", value = 5 } } end)");
    EXPECT_EQ(eval("local names = {} for name in pairs(require('ui/bar')) do names[#names + 1] = name end table.sort(names) return names"),
              "{ \"before\", \"value\" }");
    eval("require('ui/bar').before = 'HP '");
    UI::i().runAll();
    EXPECT_EQ(test_->text("x"), "HP 5");
    eval("require('ui/bar').height = 5");
    EXPECT_EQ(takeMessages(), "console:1: \"height\" is no option of ui/bar, only: before, value\n");
}

TEST_F(ComponentsTest, ChildrenInTheBracesGoWhereTheComponentPutsThem) {
    screen(R"(local box = ui.component(function(o) return { name = "box", { name = "title" }, { name = "body", ui.each(o) }, { name = "end" } } end)
return ui.component(function()
	return { box{ { name = "a" }, false, ui.each({ "b", "c" }, function(v) return { name = v } end), { name = "d" } } }
end)
)");
    EXPECT_EQ(children("box"), "title body end");
    EXPECT_EQ(children("body"), "a b c d");
    EXPECT_EQ(messages(), "");
}

TEST_F(ComponentsTest, AComponentReturnsAnotherOneOrNothing) {
    start();
    eval("live.kind = \"a\"");
    screen(R"(local a = ui.component(function() return { name = "a" } end)
local b = ui.component(function() return a{ name = "b" } end)
local one = ui.component(function() return live.kind == "a" and a{} or live.kind == "b" and b{} or false end)
return ui.component(function() return { name = "page", { name = "first" }, one{}, { name = "last" } } end)
)");
    EXPECT_EQ(children("page"), "first a last");
    run("live.kind = \"b\"");
    EXPECT_EQ(children("page"), "first b > a last") << "it has both names";
    EXPECT_EQ(TestUI::find("b"), TestUI::find("a"));
    run("live.kind = \"c\"");
    EXPECT_EQ(children("page"), "first last");
    run("live.kind = \"a\"");
    EXPECT_EQ(children("page"), "first a last") << "back at its place";
    EXPECT_EQ(messages(), "");
}

TEST_F(ComponentsTest, RowsKeepWhatTheyKnow) {
    start();
    eval("live.items = { { id = \"a\" }, { id = \"b\" }, { id = \"c\" } }");
    screen(R"(local row = ui.component({ item = ui.needed }, function(o)
	local self = ui.state{ count = 0 }
	return { height = 20, scroll = "y", { name = "count", width = 100, height = 100, text = self.count, on_click = function() self.count = self.count + 1 end } }
end)
return ui.component(function() return { name = "page", ui.each(live.items, row) } end)
)");
    test_->click("b/count");
    test_->click("c/count");
    test_->click("c/count");
    node("b").scrolled.y = 7.0F;
    const auto what = [&] {
        std::string all;
        for (const auto* name : {"a", "b", "c"}) {
            all +=
                test_->has(name) ? fmt::format("{}{}{} ", name, test_->text(fmt::format("{}/count", name)), node(name).scrolled.y > 0 ? " scrolled" : "") : "";
        }
        return all;
    };
    const u32 birth = node("b").birth;
    EXPECT_EQ(what(), "a0 b1 scrolled c2 ");
    run("live.items = { { id = \"new\" }, { id = \"a\" }, { id = \"b\" }, { id = \"c\" } }");
    EXPECT_EQ(what(), "a0 b1 scrolled c2 ");
    run("live.items = { { id = \"c\" }, { id = \"b\" }, { id = \"new\" }, { id = \"a\" } }");
    EXPECT_EQ(children("page"), "c b new a");
    EXPECT_EQ(what(), "a0 b1 scrolled c2 ");
    run("live.items = { { id = \"b\" } }");
    EXPECT_EQ(what(), "b1 scrolled ");
    EXPECT_EQ(node("b").birth, birth) << "it is still the same element";
    run("live.items = { { id = \"a\" }, { id = \"b\" }, { id = \"c\" } }");
    EXPECT_EQ(what(), "a0 b1 scrolled c0 ") << "what was gone begins anew";
    run("live.items = { { id = \"c\" }, { id = \"b\" }, { id = \"b\" } }");
    EXPECT_EQ(takeMessages(), "test/page.lua:5: test/page > page: two children are called \"b\", names have to be different\n");
}

TEST_F(ComponentsTest, ARowWithoutAnIdIsItsPlace) {
    start();
    eval("live.items = { { n = 1 }, { n = 2 }, { n = 3 } }");
    screen(R"(return ui.component(function()
	return { name = "page", ui.each(live.items, function(item) return { scroll = "y", height = 10, { height = 50, text = item.n } } end) }
end)
)");
    node("page");
    const auto second = [] { return UI::i().tree_[node("page").first].next; };
    UI::i().tree_[second()].scrolled.y = 5.0F;
    const u32 birth = UI::i().tree_[second()].birth;
    run("live.items = { { n = 9 }, { n = 8 } }");
    EXPECT_EQ(UI::i().tree_[second()].birth, birth);
    EXPECT_EQ(UI::i().tree_[second()].scrolled.y, 5.0F);
    EXPECT_EQ(messages(), "");
}

TEST_F(ComponentsTest, RowsOfTwoListsAreDifferentOnesAlsoWithTheSameIds) {
    start();
    eval("live.version = 1");
    screen(R"(local function rows(name) return ui.each({ { id = 1 }, { id = 2 } }, function(item) return { text = name .. item.id } end) end
return ui.component(function() return { name = "page", gap = live.version, ui.each{ rows("a"), rows("b") }, rows("c"), rows("d") } end)
)");
    const auto texts = [] {
        std::string all;
        const auto& tree = UI::i().tree_;
        for (u32 n = node("page").first; n != ui::NONE; n = tree[n].next) {
            all += tree[n].spec.text + " ";
        }
        return all;
    };
    EXPECT_EQ(texts(), "a1 a2 b1 b2 c1 c2 d1 d2 ");
    const auto birth_of_last = [] { return UI::i().tree_[node("page").last].birth; };
    const u32 birth = birth_of_last();
    run("live.version = 2");
    EXPECT_EQ(texts(), "a1 a2 b1 b2 c1 c2 d1 d2 ");
    EXPECT_EQ(birth_of_last(), birth) << "they are the same elements as before";
    EXPECT_EQ(messages(), "");
}

TEST_F(ComponentsTest, ItemsThatAreTextsOrNumbersAreTheirOwnNames) {
    screen(R"(return ui.component(function() return { name = "page",
	ui.each({ "x", "y" }, function(v, i) return { text = i .. v } end),
	ui.each({ 5, 7 }, function(v, i) return { text = i .. v } end),
	ui.each({ 7 }, function(v) return { name = "other" .. v } end),
	ui.each(false, function() return {} end), ui.each(nil, function() return {} end),
	ui.each({ { name = "own" }, false, { name = "last" } }),
} end)
)");
    EXPECT_EQ(children("page"), "x y 5 7 other7 own last");
    EXPECT_EQ(test_->text("7"), "27");
    EXPECT_EQ(messages(), "");
}

TEST_F(ComponentsTest, ANameKeepsAnElementWhereverItGoes) {
    start();
    eval("live.is_swapped = false");
    screen(R"(return ui.component(function()
	local a, b = { name = "a" }, { name = "b" }
	return { name = "page", live.is_swapped and b or a, { name = "middle" }, live.is_swapped and a or b, {} }
end)
)");
    const u32 birth = node("a").birth;
    run("live.is_swapped = true");
    EXPECT_EQ(children("page"), "b middle a -");
    EXPECT_EQ(node("a").birth, birth);
}

TEST_F(ComponentsTest, AnotherKindOfComponentBeginsAnew) {
    start();
    eval("live.kind = 1");
    screen(
        R"(local function counter() local self = ui.state{ count = 0 } return { text = self.count, on_click = function() self.count = self.count + 1 end } end
local a, b = ui.component(counter), ui.component(counter)
local c = ui.component(counter)
return ui.component(function() return { live.kind == 1 and a{ name = "x" } or live.kind == 2 and c{ name = "x" } or { name = "x" } } end)
)");
    test_->click("x");
    EXPECT_EQ(test_->text("x"), "1");
    run("live.kind = 2");
    EXPECT_EQ(test_->text("x"), "0");
    test_->click("x");
    run("live.kind = 3");
    EXPECT_EQ(test_->text("x"), "");
    run("live.kind = 2");
    EXPECT_EQ(test_->text("x"), "0") << "the state was gone with it";
}

TEST_F(ComponentsTest, AnOptionCanBeCalledName) {
    screen(R"(local skill = ui.component({ name = ui.needed }, function(o) return { name = "skill", text = o.name } end)
return ui.component(function() return { name = "page", skill{ name = "Dash" }, skill{ name = "Dash" } } end)
)");
    EXPECT_EQ(test_->text("skill"), "Dash");
    EXPECT_EQ(messages(), "") << "both are no names of elements";
}

TEST_F(ComponentsTest, TheSameTableTwiceIsTwoElements) {
    screen(R"(local box = ui.component({ width = 5 }, function(o) return { width = o.width } end)
local same = { width = 7 }
return ui.component(function() return { name = "page", box(same), box(same), same, same } end)
)");
    EXPECT_EQ(UI::i().tree_.count(), 5U);
    EXPECT_EQ(messages(), "");
}

TEST_F(ComponentsTest, ATableForTwoComponentsHasNoDefaultsOfTheFirstOne) {
    screen(R"(local first = ui.component({ font_size = 40, width = 5 }, function(o) return { name = "first", font_size = o.font_size, width = o.width } end)
local second = ui.component(function() return { name = "second", font_size = 10 } end)
local both = { width = 100 }
return ui.component(function() return { first(both), second(both) } end)
)");
    EXPECT_EQ(node("first").spec.place.font_size, 40.0F);
    EXPECT_EQ(node("second").spec.place.font_size, 10.0F);
    EXPECT_EQ(places("first second"), "first 0 0 100 0, second 0 0 100 0");
}

TEST_F(ComponentsTest, AComponentMayReturnTheSameTableAgain) {
    start();
    eval("live.n = 1");
    screen("local e = { name = \"e\" }\nreturn ui.component(function() e.text = live.n return e end)");
    EXPECT_EQ(test_->text("e"), "1");
    run("live.n = 2");
    EXPECT_EQ(test_->text("e"), "2");
}

TEST_F(ComponentsTest, WhatTheCallerSaysGoesThroughTwoComponents) {
    start();
    eval("live.w = 100 live.bad = false");
    screen(R"(local inner = ui.component(function() if live.bad then error("bad") end return { name = "x", height = 10 } end)
local outer = ui.component(function() return inner{} end)
return ui.component(function() return { outer{ width = live.w } } end)
)");
    EXPECT_EQ(test_->rect("x").size().x, 100.0F);
    run("live.w = 200");
    EXPECT_EQ(test_->rect("x").size().x, 200.0F);
    run("live.bad = true live.w = 300");
    EXPECT_EQ(takeMessages(), "test/page.lua:1: test/page: bad\n");
    run("live.bad = false");
    EXPECT_EQ(test_->rect("x").size().x, 300.0F) << "also when it has failed in between";
    EXPECT_EQ(messages(), "");
}

TEST_F(ComponentsTest, TwoComponentsOfOneLineAreTwoKinds) {
    start();
    eval("live.tab = 1");
    screen(R"(local function page(text) return ui.component(function()
	local self = ui.state{ count = 0 }
	return { name = "x", text = text .. self.count, on_click = function() self.count = self.count + 1 end }
end) end
local map, skills = page("map"), page("skills")
return ui.component(function() return { live.tab == 1 and map{} or skills{} } end)
)");
    test_->click("x");
    EXPECT_EQ(test_->text("x"), "map1");
    run("live.tab = 2");
    EXPECT_EQ(test_->text("x"), "skills0");
}

TEST_F(ComponentsTest, OptionsCanBeTheSameTableAgain) {
    start();
    eval("live.n = 1 live.w = 10");
    screen(R"(local inner = ui.component({ text = "" }, function(o) return { name = "x", text = o.text } end)
local same = inner{}
return ui.component(function() same.text = live.n same.width = live.w return { same } end)
)");
    run("live.n = 2 live.w = 20");
    EXPECT_EQ(test_->text("x"), "2");
    EXPECT_EQ(test_->rect("x").size().x, 20.0F);
    EXPECT_EQ(messages(), "");
}

TEST_F(ComponentsTest, ASettingsPageHasSpecialLines) {
    write("ui/settings_pages.lua", R"(local setting = require("mle/ui/setting")
local line = ui.component(function() return setting{ text = "special", value = true, on_change = function() end } end)
return { { id = "video", line, "ui.scale", line } }
)");
    write("languages/en.lua", "Data.en[\"settings.video\"] = \"Video\"");
    start();
    screen("local settings = require(\"mle/ui/settings\")\nreturn ui.component(function() return settings{ on_close = function() end } end)");
    EXPECT_TRUE(test_->has("line 1"));
    EXPECT_TRUE(test_->has("line 3"));
    EXPECT_EQ(messages(), "");
}
