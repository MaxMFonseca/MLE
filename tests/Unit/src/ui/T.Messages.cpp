#include <gtest/gtest.h>
#include <spdlog/fmt/fmt.h>

#include <string>
#include <string_view>

#include "UITest.h"
#include "mle/ui/UI.h"

namespace {
class MessagesTest : public UITest {
  protected:
    /// What is said about this file
    std::string messagesOf(const std::string& module, std::string_view code) {
        write(module + ".lua", code);
        test_ ? (void)reload() : start();
        test_->screens_.clear();
        takeMessages();
        test_->open(module);
        return takeMessages();
    }
    /// The same for the inside of a function that returns an element. It begins in line 2.
    std::string messagesOf(std::string_view code) {
        const auto module = fmt::format("test/page{}", ++pages_);
        auto messages = messagesOf(module, fmt::format("return ui.component(function()\n{}\nend)\n", code));
        for (usize at = messages.find(module); at != std::string::npos; at = messages.find(module, at)) {
            messages.replace(at, module.size(), "page");
        }
        return messages;
    }

  private:
    int pages_ = 0;
};
}  // namespace

TEST_F(MessagesTest, EveryWrongKeyIsToldWithItsLine) {
    EXPECT_EQ(messagesOf("test/wrong", R"(local button = require("mle/ui/button")
return ui.component(function()
	return {
		modal = true, name = "page",
		{ name = "a", wrap = true },
		{ name = "b", dir = "row", columns = 3 },
		{ name = "c", zoom = { 1, 2 } },
		{ name = "d", width = "wide" },
		{ name = "e", background = "slate850" },
		{ name = "f", on_click = "play" },
		{ name = "g", text = {} },
		{ name = "h", hover = { colour = "white" } },
		{ name = "i", style = { on_click = print } },
		{ name = "j", at = "middle" },
		button{ name = "k", text = "K", colour = "red500" },
		button,
		"hello",
		{ name = "l", drag = 1, on_click = print },
	}
end)
)"),
              R"(test/wrong.lua:5: test/wrong > page > a: "wrap" needs dir = "row"
test/wrong.lua:6: test/wrong > page > b: "columns" makes a grid, it cannot be together with "dir" or "wrap"
test/wrong.lua:7: test/wrong > page > c: "zoom" needs scroll = "free"
test/wrong.lua:8: test/wrong > page > d: "width" expects a number, "50%", "rest" or "fit", not "wide"
test/wrong.lua:9: test/wrong > page > e: "background" expects a colour or { top = , bottom = }, not "slate850"
test/wrong.lua:10: test/wrong > page > f: "on_click" expects a function, not "play"
test/wrong.lua:11: test/wrong > page > g: "text" expects a text or a number, not a table
test/wrong.lua:12: test/wrong > page > h: unknown key "colour" in "hover", did you mean "color"?
test/wrong.lua:13: test/wrong > page > i: a style cannot have "on_click", only what an element looks like
test/wrong.lua:14: test/wrong > page > j: "at" expects one of the nine words like "top_left", "fill", "above", "below", "left_of", "right_of", "cursor", { x, y } or a place in the world { x, y, z }, not "middle"
test/wrong.lua:15: test/wrong > page > k: "colour" is no option of this component and no key of an element, did you mean "color"?
test/wrong.lua:2: test/wrong > page: button is a component, write button{ ... }
test/wrong.lua:2: test/wrong > page: an element is a table, not "hello". A text is { text = "hello" }
test/wrong.lua:18: test/wrong > page > l: "drag" cannot be together with "on_click": accept on a pad picks it up
)");
}

TEST_F(MessagesTest, UnknownKeys) {
    EXPECT_EQ(messagesOf("return {\ntext = \"a\",\ncolour = \"white\" }"), "page.lua:4: page: unknown key \"colour\", did you mean \"color\"?\n");
    EXPECT_EQ(messagesOf("return { visible = 5 }"), "page.lua:2: page: unknown key \"visible\"\n");
    EXPECT_EQ(messagesOf("return { [true] = 5 }"), "page.lua:1: page: unknown key true\n");
}

TEST_F(MessagesTest, NamesHaveToBeDifferent) {
    EXPECT_EQ(
        messagesOf("test/names", R"(return ui.component(function()
	return { modal = true, name = "page",
		{ name = "x", text = "a" }, { name = "x", text = "b" },
		{ name = "boss", text = "Boss", enter = { opacity = 0, width = 5 } },
	}
end)
)"),
        R"(test/names.lua:4: test/names > page > boss: "enter" cannot change "width", only the look: colours, border, radius, shadow, outline, opacity, scale, x, y, filled
test/names.lua:1: test/names > page: two children are called "x", names have to be different
)");
}

TEST_F(MessagesTest, MistakesOfFunctionsLeaveTheRestOnTheScreen) {
    EXPECT_EQ(messagesOf("test/errors", R"(local button = require("mle/ui/button")
local needs = ui.component({ value = ui.needed }, function(o) return { text = o.valeu } end)
local typo = ui.component(function() local self = ui.state{ open = false } return { text = self.opne and "a" or "b" } end)
return ui.component(function()
	return {
		modal = true, name = "page",
		{ name = "fine", text = "fine" },
		needs{ name = "one" }, needs{ name = "two", value = 1 }, typo{},
		button{ text = "x", tooltip = 5 },
		{ name = "nil value", on_click = function() local a = nil; a.b = 1 end, text = "click" },
	}
end)
)"),
              R"(test/errors.lua:8: test/errors: test/errors#needs needs the option "value"
test/errors.lua:2: test/errors > page > one: "valeu" is no option of test/errors#needs, only: value
test/errors.lua:3: test/errors > page: there is no "opne" in ui.state{ ... } of this component, only: open
)");
    EXPECT_EQ(test_->text("fine"), "fine");
    test_->click("nil value");
    EXPECT_EQ(takeMessages(), "test/errors.lua:10: test/errors > page > nil value: on_click: attempt to index local 'a' (a nil value)\n");
}

TEST_F(MessagesTest, SeveralMistakesAreAlwaysToldInTheSameOrder) {
    for (int i = 0; i < 5; ++i) {  // Lua has another order for the keys of a table whenever it starts.
        test_.reset();
        EXPECT_EQ(messagesOf("test/order", R"(local needs = ui.component({ a = ui.needed, b = ui.needed, c = ui.needed }, function() return {} end)
return ui.component(function() return { foo = 1, y = "a", width = "b", opacity = {}, hover = { x = "c", border = "d" }, needs{} } end)
)"),
                  "test/order.lua:2: test/order: test/order#needs needs the option \"a\"\n"
                  "test/order.lua:2: test/order: test/order#needs needs the option \"b\"\n"
                  "test/order.lua:2: test/order: test/order#needs needs the option \"c\"\n"
                  "test/order.lua:2: test/order: \"width\" expects a number, \"50%\", \"rest\" or \"fit\", not \"b\"\n"
                  "test/order.lua:2: test/order: \"opacity\" expects a number, not a table\n"
                  "test/order.lua:2: test/order: \"y\" expects a number, not \"a\"\n"
                  "test/order.lua:2: test/order: \"border\" in \"hover\" expects a number, not \"d\"\n"
                  "test/order.lua:2: test/order: \"x\" in \"hover\" expects a number, not \"c\"\n"
                  "test/order.lua:2: test/order: unknown key \"foo\"\n");
    }
}

TEST_F(MessagesTest, DataThatNobodyHasSet) {
    EXPECT_EQ(messagesOf("test/boss", "return ui.component(function() return { modal = true, text = live.boss.nme } end)"),
              "test/boss.lua:1: test/boss: live.boss is read, but nobody has set it\n"
              "test/boss.lua:1: test/boss: attempt to index field 'boss' (a nil value)\n");
    UI::i().set("boss", [](lua::TableWriter& w) {
        w.put("name", "The Old Oak");
        w.put("max", 9000);
    });
    test_->wait(0.01F);
    EXPECT_EQ(takeMessages(), "test/boss.lua:1: test/boss: there is no \"nme\" here, C++ only wrote: max, name\n");
}

TEST_F(MessagesTest, WhatAComponentCanReturn) {
    EXPECT_EQ(messagesOf("local a = {}"), "page.lua:1: page: the component returns nothing. Is a \"return\" missing? For no element write \"return false\"\n");
    EXPECT_EQ(messagesOf("return false"), "");
    EXPECT_EQ(messagesOf("return nil"), "");
    EXPECT_EQ(messagesOf("return ui.each({ {} })"), "page.lua:1: page: a component returns one element, not a list\n");
    EXPECT_EQ(messagesOf("return 5"), "page.lua:1: page: an element is a table, not 5\n");
    EXPECT_EQ(messagesOf("return { { ui.each({ 1 }) }, ui.each({ ui.each({ {} }) }), print }"),
              "page.lua:1: page: an element is a table, not 1\n"
              "page.lua:1: page: an element is a table, not a function\n");
    for (const auto* meta : {"{}", "{ __metatable = true }", "{ __metatable = \"mine\" }"}) {
        const auto table = fmt::format("setmetatable({{ name = \"a\" }}, {})", meta);
        const std::string expected = "page.lua:1: page: an element is a plain table, not one with a metatable\n";
        EXPECT_EQ(messagesOf(fmt::format("return {{ {0}, ui.each({{ {0} }}), ui.each({{ 1 }}, function() return {0} end) }}", table)), expected);
        EXPECT_EQ(messagesOf("return " + table), expected);
    }
}

TEST_F(MessagesTest, State) {
    const std::string set = "local self = ui.state{ open = false } ";
    EXPECT_EQ(messagesOf(set + "return { name = \"x\", width = 20, height = 20, on_click = function() self.open = nil end }"), "");
    test_->click("x");
    EXPECT_EQ(takeMessages(), "test/page1.lua:2: test/page1 > x: on_click: \"open\" cannot become nil, use false\n");
    EXPECT_EQ(messagesOf(set + "self.open = true return {}"), "page.lua:2: page: \"open\" is changed while the screen is described. Do that in a handler\n");
    EXPECT_EQ(messagesOf(set + set + "return {}"), "page.lua:2: page: this component has a ui.state already, put all values into that one\n");
    EXPECT_EQ(messagesOf("ui.state(5) return {}"), "page.lua:2: page: ui.state needs the first values, like ui.state{ open = false }\n");
    EXPECT_EQ(messagesOf("test/rows",
                         R"(local row = ui.component({ item = ui.needed }, function(o) local self = ui.state{ open = false } return { text = o.item.text } end)
return ui.component(function() return { name = "page", ui.each({ { text = "a" }, { text = "b" } }, row) } end)
)"),
              "test/rows.lua:1: test/rows > page: a row of a list has a ui.state, so every item of the list needs an id\n");
}

TEST_F(MessagesTest, Data) {
    start();
    UI::i().set("gold", 5);
    EXPECT_EQ(messagesOf("return { name = \"x\", text = live.gold, on_click = function() live.gold = 6 end }"), "");
    test_->click("x");
    EXPECT_EQ(takeMessages(), "test/page1.lua:2: test/page1 > x: on_click: live.gold belongs to C++, a script cannot change it\n");
    EXPECT_EQ(messagesOf("live.silver = 5 return {}"), "page.lua:2: page: live.silver is changed while the screen is described. Do that in a handler\n");
    eval("live[\"a.b\"] = 5");
    EXPECT_EQ(takeMessages(), "console:1: \"a.b\" is no name for live, it has to be a text without a point\n");
    EXPECT_EQ(messagesOf("return live[nil]"), "page.lua:2: page: nil is no name for live, it has to be a text without a point\n");
    EXPECT_EQ(messagesOf("test/early", "local gold = live.gold\nreturn ui.component(function() return { text = gold } end)\n"),
              "test/early.lua:1: live.gold is read while the file is loaded, there it never changes. Read it inside of the component\n");
    EXPECT_EQ(messagesOf("cvars[\"ui.scale\"] = 1 return {}"),
              "page.lua:2: page: the CVar ui.scale is changed while the screen is described. Do that in a handler\n");
}

TEST_F(MessagesTest, ComponentsAndScreens) {
    EXPECT_EQ(messagesOf("local late = ui.component(function() return {} end) return late{}"),
              "page.lua:2: page: ui.component belongs to the top of a file, not into a component\n");
    EXPECT_EQ(messagesOf("test/none", "return { text = \"x\" }\n"),
              "test/none: test/none is no screen, its file has to return ui.component(function() ... end)\n");
    EXPECT_EQ(messagesOf("test/wrong", "local page = ui.component({ text = \"x\" })\nreturn page\n"),
              "test/wrong.lua:1: ui.component needs a function that returns an element, and in front of it the options that it has\n");
    EXPECT_EQ(messagesOf("ui.open(\"test/none\") return {}"), "page.lua:2: page: ui.open is called while the screen is described. Do that in a handler\n");
    EXPECT_EQ(messagesOf("return ui.needed.x.y"), "page.lua:2: page: attempt to index field 'x' (a nil value)\n");
    eval("ui.close() return 0");
    EXPECT_EQ(takeMessages(), "console:1: ui.close() without a name closes the screen of the handler that calls it. Here is no handler, so say which\n");
    eval("ui.open = 5");
    EXPECT_EQ(takeMessages(), "console:1: ui.open cannot be changed, because everybody uses it\n");
    eval("ui.opne(\"test/page1\")");
    EXPECT_EQ(takeMessages(), "console:1: there is no ui.opne, only: close, component, each, needed, open, patch, plain, state\n");
    eval("ui.open(5) return 0");
    EXPECT_EQ(takeMessages(), "console:1: ui.open needs the name of a file, like ui.open(\"ui/pause\"), and behind it maybe options in braces\n");
}

TEST_F(MessagesTest, NamesOfActions) {
    EXPECT_EQ(messagesOf("return { width = 9, on_action = { [\"ui.nxt_tab\"] = print } }"),
              "page.lua:2: page: there is no action \"ui.nxt_tab\", did you mean \"ui.next_tab\"?\n");
    EXPECT_EQ(messagesOf("return { text = \"<key:ui.acept>\" }"), "page.lua:2: page: there is no action \"ui.acept\", did you mean \"ui.accept\"?\n");
}

TEST_F(MessagesTest, Texts) {
    EXPECT_EQ(messagesOf("return { text = \"<redd400>a</>\" }"), "page.lua:2: page: \"<redd400>\" is no mark: a colour, b, a file, key: or /\n");
    EXPECT_EQ(messagesOf("return { text = \"<icons/fier.png>\" }"), "page.lua:2: page: there is no file \"icons/fier.png\"\n");
    EXPECT_EQ(messagesOf("return { text = \"a < b\" }"), "page.lua:2: page: \"<\" begins a mark, for the sign itself write \"<<\"\n");
    EXPECT_EQ(messagesOf("return { text = \"\\228\\184\\173\" }"), "page.lua:2: page: no font has the letter \"中\" (U+4E2D)\n");
    EXPECT_EQ(messagesOf("return { text = tr(\"menu.plya\") }"), "page.lua:2: page: there is no text \"menu.plya\" in languages/en.lua\n");
}

TEST_F(MessagesTest, Children) {
    EXPECT_EQ(messagesOf("return { [0] = {}, { text = \"a\" } }"), "page.lua:1: page: [0] is no place for a child, they are [1], [2], ...\n");
    EXPECT_EQ(messagesOf("return { [1.5] = {} }"), "page.lua:1: page: [1.5] is no place for a child, they are [1], [2], ...\n");
    EXPECT_EQ(messagesOf("local a = {} a[1] = a return a"), "page.lua:1: page: more than 200 elements are in each other. Is one of them in itself?\n");
}

TEST_F(MessagesTest, EachIsToldOnceUntilTheNextReload) {
    messagesOf("test/often", "return ui.component(function() return { text = live.x .. \"a\" } end)\n");
    const auto change = [&](int value) {
        eval(fmt::format("live.x = {{ {} }}", value));
        test_->wait(0.01F);
    };
    change(1);
    EXPECT_EQ(takeMessages(), "test/often.lua:1: test/often: attempt to concatenate field 'x' (a table value)\n");
    change(2);
    change(3);
    EXPECT_EQ(takeMessages(), "");
    write("test/other.lua", "");
    reload();
    EXPECT_EQ(takeMessages(), "test/often.lua:1: test/often: attempt to concatenate field 'x' (a table value)\n");
}

/// What a script breaks inside of the core is not the end of the other screens.
TEST_F(MessagesTest, OneBrokenScreenLeavesTheOthers) {
    write("test/other.lua", "return ui.component(function() return { name = \"other\", text = live.n } end)");
    const auto breaks = [&](const std::string& code) {
        start();
        eval("live.n = 1");
        screen(code);
        test_->open("test/other");
        run("live.n = 2");
        EXPECT_EQ(test_->text("other"), "2") << code;
        run("live.n = 3");
        EXPECT_EQ(test_->text("other"), "3") << code;
        return takeMessages();
    };
    EXPECT_EQ(breaks("local inner = ui.component(function(o)\nsetmetatable(o, {}) return { name = \"in\" } end)\n"
                     "return ui.component(function() return { inner{ width = live.n } } end)"),
              "test/page.lua:2: test/page: cannot change a protected metatable\n");
    EXPECT_TRUE(breaks("local meta = { __eq = function()\nerror(\"boom\") end }\n"
                       "return ui.component(function() return { name = live.n and \"page\", padding = setmetatable({ x = 1 }, meta) } end)")
                    .contains("test/page.lua:2: test/page: boom\n"));
}

TEST_F(MessagesTest, WhatACoroutineAndAComponentCannotDo) {
    write("test/other.lua", "return ui.component(function() return { name = \"other\" } end)");
    screen(
        "return ui.component(function() return { name = \"x\", width = 20, height = 20, on_click = function()\n"
        "coroutine.wrap(function()\nui.open(\"test/other\") end)() end } end)");
    test_->click("x");
    EXPECT_EQ(takeMessages(),
              "test/page.lua:3: test/page > x: on_click: ui.open does not work in a coroutine, because the screen runs at once. Call it outside of it\n");
    EXPECT_FALSE(test_->has("other"));
    screen("return ui.component(function()\ncvars.reset(\"ui.scale\") return {} end)");
    EXPECT_EQ(takeMessages(), "test/page.lua:2: test/page: cvars.reset is called while the screen is described. Do that in a handler\n");
}
