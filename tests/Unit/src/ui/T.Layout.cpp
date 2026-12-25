#include <gtest/gtest.h>
#include <spdlog/fmt/fmt.h>

#include <string>
#include <string_view>
#include <tuple>

#include "UITest.h"
#include "mle/ui/Box.h"
#include "mle/ui/Layout.h"
#include "mle/ui/Text.h"
#include "mle/ui/UI.h"
#include "mle/utils/String.h"
#include "mle/utils/Types.h"

namespace {
/// Shows the table of an element on a page with 1000 x 600 units. A letter is half as wide as its size, so 10 units, and a line 1.2 times as high,
/// so 24 units.
class LayoutTest : public UITest {
  protected:
    void SetUp() override {
        write("icons/gold.png", png(64, 64));
        write("icons/wide.png", png(200, 100));
        write("test/page.lua", "return ui.component(function() return live.page end)");
        start();
        eval(
            "live.page = false\n"
            "letters = 'abcdefghijklmnopqrstuvwxyz'\n"
            "function called(element, count)\n"  // In their order: a, b, c, ...
            "\tfor _, child in ipairs(element) do\n"
            "\t\tcount = count + 1\n"
            "\t\tchild.name = child.name or letters:sub(count, count)\n"
            "\t\tcount = called(child, count)\n"
            "\tend\n"
            "\treturn count\n"
            "end");
        test_->open("test/page");
    }

    void show(const std::string& table) {
        eval(fmt::format("page = {} page.font = page.font or 'test' called(page, 0) live.page = page", table));
        std::ignore = UI::i().core_->call("update");
        UI::i().layout_.run(vec2f{1000, 600});
        for (const auto& [node, key, text] : UI::i().layout_.takeProblems()) {
            std::ignore = UI::i().core_->call("report", node, key, text);
        }
        EXPECT_EQ(takeMessages(), "") << table;
    }

    static std::string places(std::string_view names) { return UITest::places(names, vec2f{1000, 600}); }

    struct Case {
        std::string_view rule;
        std::string table;
        std::string expected;  // Those that are not in here are not looked at.
    };
    void check(std::initializer_list<Case> cases) {
        for (const auto& [rule, table, expected] : cases) {
            show(table);
            std::string names;
            for (const auto part : split(expected, ',')) {
                names += (names.empty() ? "" : " ") + std::string{split(trim(part), ' ').front()};
            }
            EXPECT_EQ(places(names), expected) << rule << ": " << table;
        }
    }
};
}  // namespace

// The cases of the specification, with its numbers ----------------------------------------------------------------------------------------

TEST_F(LayoutTest, Columns) {
    check({
        {"natural sizes, gap, padding", R"({ padding = 10, gap = 5, { width = 100, height = 50 }, { text = "hello" } })", "a 10 10 100 50, b 10 65 50 24"},
        {"rest and percent",
         R"({ width = 200, height = 300, gap = 10, { width = "rest", height = 50 }, { width = "50%", height = "rest" }, { height = "25%", width = 20 } })",
         "a 0 0 200 50, b 0 60 100 162.5, c 0 232.5 20 67.5"},
        {"the minimum wins over the maximum", R"({ { width = 100, min_width = 60, max_width = 40, height = 10 } })", "a 0 0 60 10"},
        {"x and y move without changing anything", R"({ { width = 10, height = 10, x = 5, y = 5 }, { width = 10, height = 10 } })",
         "a 5 5 10 10, b 0 10 10 10"},
        {"a smaller one stays in its middle", R"({ { width = 100, height = 80, scale = 0.5, padding = 10, { width = 20, height = 20, x = 10 } } })",
         "a 25 20 50 40, b 35 25 10 10"},
        {"the other side of a picture follows from the file", R"({ { image = "icons/gold.png", height = 30 }, { image = "icons/gold.png" } })",
         "a 0 0 30 30, b 0 30 64 64"},
    });
}

TEST_F(LayoutTest, Rows) {
    check({
        {"two halves and the gap are the whole", R"({ dir = "row", width = 210, gap = 10, { width = "50%", height = 20 }, { width = "50%", height = 20 } })",
         "a 0 0 100 20, b 110 0 100 20"},
        {"rest shares, a maximum gives to the others",
         R"({ dir = "row", width = 400, gap = 0, { width = "rest", max_width = 50, height = 20 }, { width = "rest", height = 20 }, { width = "rest", height = 20 } })",
         "a 0 0 50 20, b 50 0 175 20, c 225 0 175 20"},
        {"rest has a minimum", R"({ dir = "row", width = 100, { width = 80, height = 20 }, { width = "rest", min_width = 40, height = 20 } })",
         "a 0 0 80 20, b 80 0 40 20"},
        {"children lie in the middle across",
         R"({ dir = "row", height = 100, { width = 10, height = 20 }, { width = 10, height = "rest" }, { width = 10, height = "50%" } })",
         "a 0 40 10 20, b 10 0 10 100, c 20 25 10 50"},
        {"height of the highest", R"({ dir = "row", { width = 10, height = 60 }, { width = 10, height = "rest" } })", "a 0 0 10 60, b 10 0 10 60"},
        {"what is left lies by align", R"({ dir = "row", width = 300, align = "right", gap = 10, { width = 50, height = 20 }, { width = 50, height = 20 } })",
         "a 190 0 50 20, b 250 0 50 20"},
        {"too little room, texts give way to their longest word", R"({ dir = "row", width = 200, { text = "aaaa bbbb cccc" }, { text = "dddddddd ee" } })",
         "a 0 0 101.54 48, b 101.54 0 98.46 48"},
        {"and then with smaller letters", R"({ dir = "row", width = 130, { text = "aaaaaaaaaa" }, { text = "bbbb bbbb" } })",
         "a 0 10.8 92.86 21.6*90, b 92.86 0 37.14 43.2*90"},
        {"a text with one line gives way first", R"({ dir = "row", width = 200, { text = "aaaaaaaaaaaaaaa", max_lines = 1 }, { text = "bbbbbbbbbb" } })",
         "a 0 3 100 18*75, b 100 0 100 24"},
        {"nothing fits, so it sticks out by align",
         R"({ dir = "row", width = 100, align = "center", { width = 80, height = 10 }, { width = 80, height = 10 } })", "a -30 0 80 10, b 50 0 80 10"},
    });
}

TEST_F(LayoutTest, WrappedRows) {
    check({
        {"lines, each one a row",
         R"({ dir = "row", wrap = true, width = 100, gap = 10, { width = 40, height = 20 }, { width = 40, height = 30 }, { width = 40, height = 20 } })",
         "a 0 5 40 20, b 50 0 40 30, c 0 40 40 20"},
        {"rest shares what its line has left",
         R"({ dir = "row", wrap = true, width = 100, { width = 60, height = 20 }, { width = "rest", height = 20 }, { width = 90, height = 20 }, { width = "rest", height = 20 } })",
         "a 0 0 60 20, b 60 0 40 20, c 0 20 90 20, d 90 20 10 20"},
        {"percent of the height of its line, not of all lines",
         R"({ dir = "row", wrap = true, width = 300, height = 100, { height = "50%", aspect = 1 }, { width = 10, height = 40 } })",
         "a 0 40 20 20, b 290 30 10 40"},
    });
}

TEST_F(LayoutTest, Grids) {
    check({
        {"equal columns, a line is as high as its highest",
         R"({ columns = 2, width = 210, gap = 10, { width = "rest", height = 20 }, { width = 30, height = 40 }, { width = "rest", height = 20 } })",
         "a 0 0 100 20, b 110 0 30 40, c 0 50 100 20"},
        {"as wide as its widest child wants", R"({ columns = 3, gap = 2, { width = 10, height = 10 }, { width = 30, height = 10 } })",
         "a 0 0 10 10, b 32 0 30 10"},
        {"cell lies over cells",
         R"({ columns = 3, gap = 2, { name = "a", width = 10, height = 10 }, { width = 10, height = 10 }, { width = 10, height = 10 }, { width = 10, height = 10 }, { name = "x", cell = { 2, 1, 2, 2 } }, { name = "y", cell = { 1, 2 }, width = 4, height = 4 } })",
         "a 0 0 10 10, x 12 0 22 22, y 0 12 4 4"},
    });
}

TEST_F(LayoutTest, Texts) {
    check({
        {"breaks at the width of the parent", R"({ width = 100, { text = "aaaa bbbb cccc dddd" } })", "a 0 0 100 48"},
        {"gets smaller until its longest word fits", R"({ width = 100, { text = "aaaaaaaaaaa bb" } })", "a 0 0 100 43.2*90"},
        {"at 75% it breaks anywhere", R"({ width = 60, { text = "aaaaaaaaaaaaaaaa" } })", "a 0 0 60 54*75"},
        {"a given height", R"({ name = "a", width = 100, height = 48, text = "aaaa bbbb cccc dddd eeee ffff" })", "a 0 0 100 48*75"},
    });
}

TEST_F(LayoutTest, ElementsThatStandAlone) {
    check({
        {"nine points and percent of the whole parent",
         R"({ width = 100, height = 80, padding = 10, { at = "center", width = 20, height = 20 }, { at = "bottom_right", x = -5, width = "50%", height = 10 }, { at = { "50%", 0 }, width = 10, height = 10 } })",
         "a 40 30 20 20, b 45 70 50 10, c 45 -5 10 10"},
        {"fill and beside",
         R"({ width = 100, height = 80, border = 2, { at = "fill" }, { at = "below", width = "100%", height = 10 }, { at = "right_of", width = 10, height = 10 } })",
         "a 2 2 96 76, b 0 80 100 10, c 100 0 10 10"},
        {"at changes nothing around it", R"({ { width = 20, height = 20, { at = "top_left", width = 500, height = 500 } }, { width = 10, height = 10 } })",
         "a 0 0 20 20, b 0 0 500 500, c 0 20 10 10"},
    });
}

TEST_F(LayoutTest, WhatIsModalStaysOnTheScreen) {
    check({
        {"on the other side when there is no room",
         R"({ { at = { 965, 10 }, width = 50, height = 20, { modal = true, at = "right_of", width = 100, height = 10 } } })", "a 940 0 50 20, b 840 0 100 10"},
        {"below too", R"({ { at = { 25, 580 }, width = 50, height = 20, { modal = true, at = "below", y = 4, width = "100%", height = 100 } } })",
         "a 0 570 50 20, b 0 466 50 100"},
        {"or pushed back", R"({ { at = { 1005, 20 }, width = 50, height = 20, { modal = true, at = "above", width = "100%", height = 50 } } })",
         "a 980 10 50 20, b 950 0 50 50"},
        {"everything else sticks out", R"({ { at = { 965, 10 }, width = 50, height = 20, { at = "right_of", width = 100, height = 10 } } })",
         "a 940 0 50 20, b 990 0 100 10"},
        {"nine points of the screen, and its middle without a word",
         R"({ { width = 50, height = 20, { modal = true, at = "bottom_right", width = "10%", height = 10 }, { modal = true, width = 10, height = 10 } } })",
         "a 0 0 50 20, b 900 590 100 10, c 495 295 10 10"},
    });
}

TEST_F(LayoutTest, Ratios) {
    check({
        {"the height follows from the width", R"({ width = 200, { width = "rest", aspect = 2 }, { width = 10, height = 10 } })",
         "a 0 0 200 100, b 0 100 10 10"},
        {"the width follows from a known height", R"({ dir = "row", height = 100, { height = "100%", aspect = 0.5 }, { width = 10, height = 10 } })",
         "a 0 0 50 100, b 50 45 10 10"},
        {"both given, so it is the largest box of this shape", R"({ width = 200, height = 60, { width = "100%", height = "100%", aspect = 1 } })",
         "a 0 0 60 60"},
        {"it lies as the parent says", R"({ width = 200, height = 60, align = "bottom", { width = "100%", height = "100%", aspect = 1 } })", "a 70 0 60 60"},
        {"what is in it gets the size of this box",
         R"({ width = 200, height = 60, { width = "100%", height = "100%", aspect = 1, { width = "50%", height = "50%" } } })", "a 0 0 60 60, b 0 0 30 30"},
        {"two numbers win", R"({ { width = 200, height = 60, aspect = 1 } })", "a 0 0 200 60"},
        {"\"fill\" is a size", R"({ width = 200, height = 60, { at = "fill", aspect = 1 } })", "a 0 0 200 60"},
        {"the width takes the rest until the height is known", R"({ width = 200, height = 60, { height = "rest", aspect = 1 }, { width = 10, height = 10 } })",
         "a 0 0 50 50, b 0 50 10 10"},
        {"nothing around it moves, also when its text needs other lines then",
         R"({ columns = 2, width = 200, { height = "rest", aspect = 1, text = "aaaa bbbb cccc dddd" }, { width = 10, height = 40 }, { cell = { 2, 1 } } })",
         "a 0 0 48 48*75, b 100 0 10 40, c 100 0 100 48"},
    });
}

TEST_F(LayoutTest, ScrollAreas) {
    check({
        {"the content keeps its size", R"({ width = 100, height = 50, scroll = "y", { width = "rest", height = 40 }, { width = "rest", height = 40 } })",
         "a 0 0 100 40, b 0 40 100 40"},
        {"rest is at least what the content wants",
         R"({ width = 100, height = 50, scroll = "y", { width = "rest", height = "rest", text = "aaaa bbbb cccc dddd" } })", "a 0 0 100 50"},
        {"also across", R"({ dir = "row", width = 100, height = 50, scroll = "y", { width = "rest", height = "rest", text = "aaaa bbbb cccc dddd eeee" } })",
         "a 0 0 100 72"},
        {"also when it waits for its shape",
         R"({ dir = "row", width = 200, scroll = "y", { width = 80, height = "rest", aspect = 2, text = "aaaa bbbb cccc" } })", "a 0 16 80 40*80"},
        {"what is in there has a percentage of the height that it gets",
         R"({ dir = "row", width = 100, height = 50, scroll = "y", { height = "rest", { width = 10, height = 200 }, { height = "50%", aspect = 1 } } })",
         "a 0 0 10 200, b 0 0 10 200, c 0 200 10 10"},
        {"nobody gives way", R"({ dir = "row", width = 100, scroll = "x", { text = "aaaa bbbb cccc" }, { width = "rest", text = "dddd" } })",
         "a 0 0 140 24, b 140 0 40 24"},
        {"nothing sticks out at the beginning",
         R"({ dir = "row", width = 100, scroll = "x", align = "right", { width = 80, height = 10 }, { width = 80, height = 10 } })",
         "a 0 0 80 10, b 80 0 80 10"},
        {"the area itself can get as small as its padding", R"({ height = 100, { height = 70 }, { scroll = "y", padding = 5, { height = 200 } } })",
         "a 0 0 0 70, b 0 70 10 30, c 5 75 0 200"},
    });
}

TEST_F(LayoutTest, HowFarAnAreaCanBeMoved) {
    const auto area = [&](const std::string& table) {
        run("live.page = false");  // So that it is a new one
        show(table);
        const auto& node = UI::i().tree_[TestUI::find("a")];
        return fmt::format("{} {} to {} {}, at {} {}", node.content_begin.x, node.content_begin.y, node.content_end.x, node.content_end.y, node.scrolled.x,
                           node.scrolled.y);
    };
    EXPECT_EQ(area("{ { width = 100, height = 50, scroll = 'y', padding = 5, { width = 200, height = 100 } } }"), "0 0 to 210 110, at 0 0");
    EXPECT_EQ(area("{ { width = 100, height = 50, scroll = 'y', { height = 20 }, { at = 'below', height = 20 }, { at = 'above', height = 30 } } }"),
              "0 0 to 0 70, at 0 0")
        << "what stands alone counts too, but not what is above";
    EXPECT_EQ(area("{ { width = 100, height = 50, scroll = 'y', text = 'aaaa bbbb cccc dddd eeee' } }"), "0 0 to 0 72, at 0 0");
    EXPECT_EQ(area("{ { width = 100, height = 50, scroll = 'y', { width = 10, height = 100, y = 500 } } }"), "0 0 to 10 100, at 0 0")
        << "x and y are only a look";
    const std::string children = "{ at = { -300, 0 }, width = 20, height = 20 }, { at = { 100, 200 }, width = 20, height = 20";
    EXPECT_EQ(area("{ { width = 100, height = 50, scroll = 'free', " + children + " } } }"), "-310 -10 to 110 210, at -150 75") << "it begins in the middle";
    EXPECT_EQ(area("{ { width = 100, height = 50, scroll = 'free', " + children + ", first = true } } }"), "-310 -10 to 110 210, at 50 175") << "or here";
}

TEST_F(LayoutTest, AnAreaStaysWhereItIs) {
    show("{ { width = 100, height = 50, scroll = 'y', { height = 500 } } }");
    auto& area = UI::i().tree_[TestUI::find("a")];
    area.scrolled.y = 200.0F;
    show("{ { width = 100, height = 50, scroll = 'y', { height = 400 } } }");
    EXPECT_EQ(area.scrolled.y, 200.0F);
    show("{ { width = 100, height = 50, scroll = 'y', { height = 100 } } }");
    EXPECT_EQ(area.scrolled.y, 50.0F) << "there is not more";
    show("{ { width = 100, height = 50, scroll = 'y', scroll_reset = 1, { height = 100 } } }");
    EXPECT_EQ(area.scrolled.y, 0.0F);
}

TEST_F(LayoutTest, ALongColumnIsAsHighAsItsRows) {
    show(R"((function()
	local column = { name = "column" }
	for i = 1, 5000 do column[i] = { name = "row " .. i, width = 10, height = 16.94 } end
	return { width = 100, height = 100, scroll = "y", column }
end)())");
    const auto end = [](std::string_view name) { return ui::boxOf(UI::i().tree_, TestUI::find(name), vec2f{1000, 600}).end().y; };
    EXPECT_NEAR(end("row 5000"), 84'700.0F, 0.1F);
    EXPECT_NEAR(end("column"), 84'700.0F, 0.1F);
}
