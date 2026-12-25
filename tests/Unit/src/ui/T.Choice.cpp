#include <gtest/gtest.h>
#include <spdlog/fmt/fmt.h>

#include <cmath>
#include <string>
#include <string_view>
#include <vector>

#include "UITest.h"
#include "mle/input/Input.h"
#include "mle/ui/Tree.h"
#include "mle/ui/UI.h"
#include "mle/utils/String.h"
#include "mle/utils/Types.h"

using input::EventType;
using input::Source;

namespace {
/// b{ name } is a button with 100 x 40 units, and row, column and at put things into each other.
class ChoiceTest : public UITest {
  protected:
    void page(const std::string& elements, const std::string& keys = "width = 1000, height = 600") {
        if (!test_) {
            start();
            eval("live.on = true live.log = ''");
        }
        screen(fmt::format(
            R"(local b = ui.component({{ to = false }}, function(o) return {{ width = 100, height = 40, on_click = function() live.log = live.log .. tostring(o.to) end }} end)
return ui.component(function() return {{ name = "page", modal = true, {}, {} }} end)
)",
            keys, elements));
    }
    /// Presses directions: "r" is right, "u" up. Returns what is chosen after each one.
    std::string go(std::string_view steps) {
        std::string all;
        for (const char step : steps) {
            test_->press(step == 'u' ? "ui.up" : step == 'd' ? "ui.down" : step == 'l' ? "ui.left" : "ui.right");
            all += (all.empty() ? "" : " ") + test_->pointed();
        }
        return all;
    }
    void choose(std::string_view name) {
        const u32 n = TestUI::find(name);
        ASSERT_NE(n, ui::NONE) << name;
        UI::i().pointing_->useKeys(true);
        UI::i().pointing_->point(UI::i().tree_.idOf(n));
        test_->wait(0.05F);
    }
};
}  // namespace

TEST_F(ChoiceTest, SomethingIsChosenWhenAPageOpens) {
    page("b{ name = 1 }, b{ name = 2 }");
    EXPECT_EQ(test_->pointed(), "1") << "its first control";
    page("b{ name = 1 }, b{ name = 2, first = true }");
    EXPECT_EQ(test_->pointed(), "2");
    page("{ b{ name = 1 }, b{ name = 2, first = true } }, { first = true, b{ name = 3 }, b{ name = 4 } }");
    EXPECT_EQ(test_->pointed(), "3") << "the outermost `first` counts";
    page("{ first = true, b{ name = 3 }, b{ name = 4, first = true } }");
    EXPECT_EQ(test_->pointed(), "4") << "and then the one in there";
    page("{ first = true, text = \"nothing to press\" }, b{ name = 1 }");
    EXPECT_EQ(test_->pointed(), "1");
    page("{ text = \"nothing at all\" }");
    EXPECT_EQ(test_->pointed(), "");
    page("{ text = \"only the page\" }", "width = 1000, height = 600, on_click = function() end");
    EXPECT_EQ(test_->pointed(), "page");
}

TEST_F(ChoiceTest, TheOrderOfTheTableDecidesInRowsAndColumns) {
    page(
        R"({ dir = "row", b{ name = 1 }, { width = 30, height = 10 }, false, b{ name = 2 }, { b{ name = 3 }, b{ name = 4 } }, b{ name = 5, y = 300 } }, b{ name = 6, x = 700 })");
    EXPECT_EQ(go("rrrr"), "2 3 5 5") << "what lies far away is still the next one";
    EXPECT_EQ(go("ll"), "3 2") << "back, and then on";
    EXPECT_EQ(go("d"), "6");
    choose("3");
    EXPECT_EQ(go("ddu"), "4 6 4") << "out of the column, and back to where the step came from";
}

TEST_F(ChoiceTest, ThereIsNoWayAround) {
    page("b{ name = 1 }, b{ name = 2 }");
    EXPECT_EQ(go("ulrdd"), "1 1 1 2 2");
}

TEST_F(ChoiceTest, TheOppositeDirectionGoesBack) {
    page(
        R"({ dir = "row", b{ name = 1 }, b{ name = 2 }, b{ name = 3 } }, b{ name = "wide", width = 300 }, { dir = "row", b{ name = 4 }, b{ name = 5 }, b{ name = 6 } })");
    choose("3");
    EXPECT_EQ(go("d"), "wide");
    EXPECT_EQ(go("d"), "5") << "the one in the middle is nearest";
    EXPECT_EQ(go("uu"), "wide 2") << "only directly after a step";
    choose("3");
    EXPECT_EQ(go("dud"), "wide 3 wide");
}

TEST_F(ChoiceTest, AStepIntoSomethingGoesToItsNearEnd) {
    page(
        R"(b{ name = "above" }, { b{ name = 1 }, b{ name = 2 }, b{ name = 3 } }, b{ name = "below" }, { b{ name = 4 }, b{ name = 5, first = true }, b{ name = 6 } })");
    choose("below");
    EXPECT_EQ(go("u"), "3");
    choose("above");
    EXPECT_EQ(go("d"), "1");
    choose("below");
    EXPECT_EQ(go("d"), "5") << "`first` counts more";
}

TEST_F(ChoiceTest, InAGridItIsTheNearest) {
    page(R"({ columns = 3, gap = 10, width = 330, b{ name = 1 }, b{ name = 2 }, b{ name = 3 }, b{ name = 4 }, b{ name = 5 } })");
    EXPECT_EQ(go("rrd"), "2 3 5") << "there is none below it";
    EXPECT_EQ(go("lr"), "4 5");
    EXPECT_EQ(go("ur"), "2 3");
}

TEST_F(ChoiceTest, InAWrappedRowItIsTheNearest) {
    page(R"({ dir = "row", wrap = true, width = 250, b{ name = 1 }, b{ name = 2 }, b{ name = 3 }, b{ name = 4 }, b{ name = 5 } })");
    EXPECT_EQ(go("rd"), "2 4");
    EXPECT_EQ(go("r"), "4") << "the end of a line is an end";
    EXPECT_EQ(go("ldu"), "3 5 3");
}

TEST_F(ChoiceTest, WhatLiesOnAPlaceOfItsParent) {
    page(R"(b{ name = "a" }, b{ name = "corner", at = "bottom_right" }, { at = { 500, 300 }, b{ name = "m1" }, b{ name = "m2" } })");
    EXPECT_EQ(go("d"), "m1") << "a is alone in the column";
    EXPECT_EQ(go("d"), "m2") << "in there it is a column again";
    EXPECT_EQ(go("r"), "corner");
    EXPECT_EQ(go("l"), "m2");
}

TEST_F(ChoiceTest, AControlInAControl) {
    page(
        R"({ name = "card", width = 300, height = 100, on_click = function() end, dir = "row", align = "right", b{ name = "buy" }, b{ name = "info" } }, b{ name = "below" })");
    EXPECT_EQ(go("rl"), "info card") << "in and out again";
    EXPECT_EQ(go("rrr"), "info card info") << "at the end of the row it goes to what is around it";
    EXPECT_EQ(go("l"), "card");
    choose("info");
    EXPECT_EQ(go("l"), "buy");
    EXPECT_EQ(go("d"), "below");
}

TEST_F(ChoiceTest, OnActionTakesADirection) {
    page(
        R"({ name = "slider", width = 100, height = 40, on_click = function() end, on_action = { ["ui.left"] = function() live.log = live.log .. "-" end, ["ui.right"] = function() live.log = live.log .. "+" end } },
	{ on_action = { ["ui.right"] = function() live.log = live.log .. "page" end }, dir = "row", b{ name = 1 }, b{ name = 2 } })");
    EXPECT_EQ(go("rrld"), "slider slider slider 1");
    EXPECT_EQ(eval("live.log"), "\"++-\"");
    EXPECT_EQ(go("rr"), "2 2");
    EXPECT_EQ(eval("live.log"), "\"++-page\"") << "one around it is asked when there is nothing more in there";
}

TEST_F(ChoiceTest, WithoutAnyControlTheActionsOfThePageCount) {
    page("{ text = \"a picture\", on_action = { [\"ui.right\"] = function() live.log = live.log .. \"next\" end } }");
    EXPECT_EQ(go("r"), "");
    EXPECT_EQ(eval("live.log"), "\"next\"");
}

TEST_F(ChoiceTest, WhatIsChosenIsVisible) {
    page(R"({ name = "list", width = 300, height = 200, scroll = "y", ui.each({ 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 }, function(i) return b{ name = i } end) })");
    const auto& list = UI::i().tree_[TestUI::find("list")];
    EXPECT_EQ(go("ddd"), "2 3 4");
    EXPECT_EQ(list.scrolled.y, 0.0F) << "it has its 40 units of room";
    EXPECT_EQ(go("d"), "5");
    EXPECT_EQ(list.scrolled.y, 40.0F);
    EXPECT_EQ(go("dddddd"), "6 7 8 9 10 10");
    EXPECT_EQ(list.scrolled.y, 200.0F);
    EXPECT_EQ(go("uuu"), "9 8 7");
    EXPECT_EQ(list.scrolled.y, 200.0F);
    EXPECT_EQ(go("u"), "6");
    EXPECT_EQ(list.scrolled.y, 160.0F);
}

TEST_F(ChoiceTest, AreasInAreas) {
    page(R"({ name = "outer", width = 400, height = 200, scroll = "y", b{ name = 1 }, { height = 300, width = 10 },
	{ name = "inner", width = 300, height = 150, scroll = "x", dir = "row", b{ name = 2, width = 250 }, b{ name = 3, width = 250 } } })");
    EXPECT_EQ(go("dr"), "2 3");
    const auto seen = item("3").seen;
    EXPECT_NEAR(seen.size.x, 250.0F, 0.01F);
    EXPECT_NEAR(seen.size.y, 40.0F, 0.01F);
}

TEST_F(ChoiceTest, APageOfAList) {
    page(
        R"(b{ name = "above" }, { name = "list", width = 300, height = 200, scroll = "y", ui.each({ 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12 }, function(i) return b{ name = i } end) })");
    choose("2");
    test_->press("ui.page_down");
    EXPECT_EQ(test_->pointed(), "7");
    test_->press("ui.page_down");
    test_->press("ui.page_down");
    EXPECT_EQ(test_->pointed(), "12");
    test_->press("ui.page_up");
    EXPECT_EQ(test_->pointed(), "7");
}

TEST_F(ChoiceTest, ATextWithoutControlsCanBeReadWithKeys) {
    page(R"({ name = "text", width = 300, height = 200, scroll = "y", { width = 10, height = 1000 } }, b{ name = "back" })");
    const auto& text = UI::i().tree_[TestUI::find("text")];
    test_->press("ui.page_down");
    EXPECT_EQ(text.scrolled.y, 180.0F);
    push({.type = EventType::AXIS, .source = Source::PAD_RSTICK, .value = {0.0F, -1.0F}});
    turn(0.1F);
    EXPECT_NEAR(text.scrolled.y, 180.0F + 120.0F, 0.1F);
    EXPECT_EQ(test_->pointed(), "back");
}

TEST_F(ChoiceTest, WhatIsGoneIsReplacedByTheNearest) {
    start();
    eval("live.items = { 1, 2, 3, 4, 5 } live.log = '' live.on = true");
    page("{ name = \"list\", ui.each(live.items, function(i) return b{ name = i } end) }, b{ name = \"back\" }");
    choose("3");
    run("live.items = { 1, 2, 4, 5 }");
    EXPECT_EQ(test_->pointed(), "4") << "it has come to the same place";
    choose("5");
    run("live.items = { 1, 2, 4 }");
    EXPECT_EQ(test_->pointed(), "4") << "and not the button that is nearer, but not in the list";
    run("live.items = {}");
    EXPECT_EQ(test_->pointed(), "back");
}

TEST_F(ChoiceTest, ANewPageBeginsWithItsFirst) {
    start();
    eval("live.tab = 1 live.log = '' live.on = true");
    page(
        R"({ dir = "row", b{ name = "tab 1" }, b{ name = "tab 2" } }, { name = "content " .. live.tab, first = true, b{ name = live.tab .. "a" }, b{ name = live.tab .. "b" } })");
    EXPECT_EQ(test_->pointed(), "1a");
    EXPECT_EQ(go("d"), "1b");
    run("live.tab = 2");
    EXPECT_EQ(test_->pointed(), "2a");
    choose("tab 2");
    run("live.tab = 3");
    EXPECT_EQ(test_->pointed(), "tab 2") << "it is still there, so nobody takes the choice away";
}

TEST_F(ChoiceTest, AfterAnotherPageAboveItEverythingIsAsBefore) {
    write("test/question.lua",
          "return ui.component(function() return { modal = true, name = \"question\", width = 50, height = 50, on_click = ui.close } end)");
    page("b{ name = 1 }, b{ name = 2 }, b{ name = 3 }");
    choose("2");
    run("ui.open('test/question')");
    test_->wait(0.4F);
    EXPECT_EQ(test_->pointed(), "question");
    test_->press("ui.accept");
    EXPECT_FALSE(has("question"));
    EXPECT_EQ(test_->pointed(), "2");
}

TEST_F(ChoiceTest, TheMouseAndTheKeysTakeTurns) {
    page("b{ name = 1, to = 1 }, b{ name = 2, to = 2 }, b{ name = 3, to = 3 }");
    const auto move = [](vec2f to, vec2f by) {
        push({.type = EventType::CURSOR, .source = Source::MOUSE, .cursor = to, .value = by});
        turn();
        turn();
    };
    const vec2f third = test_->rect("3").center();
    move(third, {7, 0});
    EXPECT_EQ(test_->pointed(), "1") << "somebody has pushed against the table";
    move(third, {2, 0});
    EXPECT_EQ(test_->pointed(), "3");
    EXPECT_EQ(go("u"), "3") << "the first press only shows it";
    EXPECT_EQ(go("u"), "2");
    move({5, 5}, {50, 50});
    EXPECT_EQ(test_->pointed(), "") << "the mouse points at nothing";
    test_->press("ui.accept");
    EXPECT_EQ(test_->pointed(), "2") << "what was chosen before";
    EXPECT_EQ(eval("live.log"), "\"\"");
    test_->press("ui.accept");
    EXPECT_EQ(eval("live.log"), "\"2\"");
}

TEST_F(ChoiceTest, AcceptCallsTheOnlyControlAfterTheMouseToo) {
    page("b{ name = 1, to = 1 }, { text = \"text\" }");
    push({.type = EventType::CURSOR, .source = Source::MOUSE, .cursor = {5, 5}, .value = {50, 50}});
    turn();
    EXPECT_EQ(test_->pointed(), "");
    test_->press("ui.accept");
    EXPECT_EQ(eval("live.log"), "\"1\"");
}

TEST_F(ChoiceTest, WhoUsesAPadInTheGameHasSomethingChosenOnAPage) {
    page("b{ name = 1 }, b{ name = 2 }");
    test_->point("2");
    test_->screens_.clear();
    turn();
    press("pad:lb");
    turn();
    release("pad:lb");
    test_->open("test/page");
    EXPECT_EQ(test_->pointed(), "1");
}

TEST_F(ChoiceTest, TheRingIsForWhatHasNoHover) {
    page(R"(b{ name = 1 }, b{ name = 2, hover = { border = 1 } }, b{ name = 3, hover = { border = 1 }, disabled = true })");
    const auto ring = [] {
        std::string all;
        for (const auto* const part : UI::i().stage_.parts()) {
            for (const auto& each : part->items) {
                all += each.kind == ui::Stage::Item::Kind::RING ? UI::i().core_->call<std::string>("name", each.id.node).value_or("?") : "";
            }
        }
        return all;
    };
    EXPECT_EQ(ring(), "1");
    go("d");
    EXPECT_EQ(ring(), "");
    go("d");
    EXPECT_EQ(ring(), "3");
    test_->point("1");
    EXPECT_EQ(ring(), "") << "the mouse shows itself";
    page("{ text = \"x\" }", "width = 1000, height = 600, on_click = function() end");
    EXPECT_EQ(ring(), "") << "never around a whole page";
}

TEST_F(ChoiceTest, TheStickTakesTheChoiceAlong) {
    page(
        R"({ name = "list", width = 300, height = 200, scroll = "y", ui.each({ 1, 2, 3, 4, 5, 6, 7, 8, 9, 10 }, function(i) return b{ name = i } end) }, b{ name = "back" })");
    push({.type = EventType::AXIS, .source = Source::PAD_RSTICK, .value = {0.0F, -1.0F}});
    turn(0.1F);
    turn(0.0F);
    EXPECT_NEAR(UI::i().tree_[TestUI::find("list")].scrolled.y, 120.0F, 0.1F);
    EXPECT_EQ(test_->pointed(), "4") << "the nearest one that can still be seen";
    turn(1.0F);
    turn(0.0F);
    push({.type = EventType::AXIS, .source = Source::PAD_RSTICK});
    turn();
    EXPECT_NE(test_->pointed(), "back");
    EXPECT_EQ(go("u"), "5");
}

TEST_F(ChoiceTest, AMapWithAPad) {
    page(
        R"({ name = "map", width = 400, height = 400, scroll = "free", zoom = { 0.5, 2 }, b{ name = "a", at = { 0, 0 } }, b{ name = "b", at = { 600, 0 }, first = true }, b{ name = "c", at = { 1200, 0 } } })");
    EXPECT_EQ(test_->pointed(), "b");
    EXPECT_NEAR(test_->rect("b").center().x, test_->rect("map").center().x, 0.01F);
    EXPECT_EQ(go("r"), "c");
    EXPECT_GE(test_->rect("map").right(), test_->rect("c").right() + 39.0F) << "the map goes along";
    push({.type = EventType::AXIS, .source = Source::PAD_LT, .value = {1.0F, 0.0F}});
    turn(0.25F);
    push({.type = EventType::AXIS, .source = Source::PAD_LT});
    turn();
    EXPECT_NEAR(test_->rect("c").width(), 100.0F * std::pow(4.0F, -0.25F), 0.5F);
}

/// A line of a dialogue goes on with a click anywhere, until there are answers.
TEST_F(ChoiceTest, AfterThePageItselfSomethingInIt) {
    start();
    eval("live.answers = false");
    screen(R"(return ui.component(function() return { name = "page", modal = true, width = 500, height = 300, on_click = not live.answers and function() end,
	live.answers and { name = "yes", width = 100, height = 40, on_click = function() end }, live.answers and { name = "no", width = 100, height = 40, on_click = function() end } } end))");
    EXPECT_EQ(test_->pointed(), "page");
    run("live.answers = true");
    EXPECT_NE(test_->pointed(), "");
    choose("yes");
    EXPECT_EQ(go("du"), "no yes");
}

/// Something at the cursor hangs beside what is chosen, also in another screen than the list.
TEST_F(ChoiceTest, WhatHangsAtTheCursorFollowsAList) {
    write("test/cursor.lua", "return ui.component(function() return { name = \"cursor\", at = \"cursor\", width = 10, height = 10 } end)");
    page("{ name = \"list\", width = 200, height = 200, scroll = \"y\", ui.each({ 1, 2, 3, 4, 5, 6, 7, 8, 9 }, function(i) return b{ name = i } end) }");
    test_->open("test/cursor");
    go("dddddd");
    ASSERT_EQ(test_->pointed(), "7");
    EXPECT_GT(UI::i().tree_[TestUI::find("list")].scrolled.y, 0.0F);
    test_->wait(0.3F);
    const Rectf row = test_->rect("7");
    EXPECT_EQ(test_->rect("cursor").pos(), (vec2f{row.pos().x + row.size().x, row.pos().y}));
}
