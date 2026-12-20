#include <gtest/gtest.h>
#include <spdlog/fmt/fmt.h>

#include <algorithm>
#include <array>
#include <span>
#include <string>
#include <string_view>
#include <tuple>

#include "UITest.h"
#include "mle/input/Input.h"
#include "mle/ui/Stage.h"
#include "mle/ui/Tree.h"
#include "mle/ui/UI.h"
#include "mle/utils/Types.h"

using input::EventType;
using input::Source;

namespace {
/// Elements write into live.log what they are told.
class MouseTest : public UITest {
  protected:
    void page(const std::string& elements, const std::string& keys = "width = 1000, height = 600") {
        if (!test_) {
            start();
        }
        eval("live.log = '' live.on = true");
        screen(fmt::format(R"(local function log(text) return function(...)
	for i = 1, select("#", ...) do text = text .. " " .. tostring((select(i, ...))) end
	live.log = live.log .. text .. "; "
end end
return ui.component(function()
	local function say(text) return function(...) log(text)(...) end end
	return {{ name = "page", {}, {} }}
end)
)",
                           keys, elements));
    }
    std::string log() {
        auto text = eval("live.log");
        eval("live.log = ''");
        text = text.substr(1, text.size() - 2);
        return text.substr(0, text.find_last_not_of(' ') + 1);
    }

    /// The mouse goes there, in units. A window with 1920 x 1080 has as many.
    static void move(f32 x, f32 y) {
        push({.type = EventType::CURSOR, .source = Source::MOUSE, .cursor = {x, y}, .value = vec2f{x, y} - Input::i().cursor().pos});
        turn();
    }
    static void wheel(f32 steps, Source source = Source::WHEEL) { push({.type = EventType::AXIS, .source = source, .value = {steps, 0.0F}}); }
    /// Whether the game has seen this press
    static bool isForGame(std::string_view button = "mouse_left") {
        press(button);
        turn();
        const bool ret = Input::i().held(input::sourceFrom(button).value_or(input::Source::NONE));
        release(button);
        turn();
        return ret;
    }
    static vec2f scrolled(std::string_view name) { return UI::i().tree_[TestUI::find(name)].scrolled; }
};
}  // namespace

TEST_F(MouseTest, AClickNeedsPressAndReleaseOnTheSameElement) {
    page(
        "{ name = \"a\", width = 100, height = 50, on_click = say(\"a\"), { name = \"in a\", width = 50, height = 50 } }, { name = \"b\", width = 100, height "
        "= 50, on_click = say(\"b\") }");
    move(10, 10);
    press("mouse_left");
    turn();
    EXPECT_EQ(log(), "");
    release("mouse_left");
    turn();
    EXPECT_EQ(log(), "a;");
    press("mouse_left");
    turn();
    move(10, 70);
    release("mouse_left");
    turn();
    EXPECT_EQ(log(), "") << "from a to b";
    press("mouse_left");
    release("mouse_left");
    press("mouse_left");
    release("mouse_left");
    turn();
    EXPECT_EQ(log(), "b; b;") << "nothing gets lost when all of it happens in one turn";
    press("mouse_left");
    turn();
    push({.type = EventType::RELEASE});
    turn();
    EXPECT_EQ(log(), "") << "another window has the focus";
}

TEST_F(MouseTest, TheHighestControlGetsIt) {
    page(R"({ at = "top_left", name = "low", width = 100, height = 100, on_click = say("low"), on_right_click = say("right") },
{ at = "top_left", name = "text", text = "something without a handler" },
{ at = "top_left", name = "high", width = 50, height = 50, on_click = say("high") })");
    move(10, 10);
    press("mouse_left");
    release("mouse_left");
    turn();
    EXPECT_EQ(log(), "high;");
    move(80, 10);
    press("mouse_left");
    release("mouse_left");
    turn();
    EXPECT_EQ(log(), "low;") << "a text lets the mouse through";
    press("mouse_right");
    turn();
    release("mouse_right");
    turn();
    EXPECT_EQ(log(), "right;");
    test_->rightClick("high");
    EXPECT_EQ(log(), "") << "what lies below it is not around it";
}

TEST_F(MouseTest, SomethingInAControlUsesItsHandler) {
    page(
        R"({ name = "card", width = 100, height = 100, on_click = say("card"), on_right_click = say("right"), { name = "icon", width = 20, height = 20, tooltip = "x" } })");
    test_->click("icon");
    EXPECT_EQ(log(), "card;");
    EXPECT_EQ(test_->pointed(), "icon");
    test_->rightClick("icon");
    EXPECT_EQ(log(), "right;");
}

TEST_F(MouseTest, NothingDisabledIsClicked) {
    page(R"({ disabled = true, { name = "x", width = 100, height = 100, on_click = say("x"), on_right_click = say("right"), on_slide = say("slide") } })");
    test_->click("x");
    test_->rightClick("x");
    EXPECT_EQ(log(), "");
}

TEST_F(MouseTest, ASliderTellsWhereTheMouseIs) {
    page(R"({ name = "bar", width = 220, height = 20, padding = { x = 10 }, on_click = say("click"), on_slide = say("part") })");
    move(60, 10);
    press("mouse_left");
    turn();
    EXPECT_EQ(log(), "part 0.25 false;") << "of the room inside of the padding";
    move(110, 300);
    EXPECT_EQ(log(), "part 0.5 false;");
    move(-50, 10);
    move(500, 10);
    EXPECT_EQ(log(), "part 0 false; part 1 false;");
    release("mouse_left");
    turn();
    EXPECT_EQ(log(), "part 1 true;");
    move(60, 10);
    EXPECT_EQ(log(), "");
}

TEST_F(MouseTest, ASliderAlwaysHearsThatItWasLetGo) {
    const auto slide = [&] {
        page(R"({ name = "bar", width = 200, height = 20, on_slide = say("part") }, live.on == 2 and { modal = true, width = 10, height = 10 })");
        move(100, 10);
        press("mouse_left");
        turn();
        EXPECT_EQ(log(), "part 0.5 false;");
    };
    slide();
    push({.type = EventType::RELEASE});  // Another window has the focus.
    turn();
    EXPECT_EQ(log(), "part 0.5 true;");
    release("mouse_left");
    turn();
    EXPECT_EQ(log(), "");
    slide();
    run("live.on = 2");
    EXPECT_EQ(log(), "part 0.5 true;") << "something modal has opened";
}

TEST_F(MouseTest, PointingAndLeavingComeInPairs) {
    page(R"({ name = "a", width = 100, height = 50, on_hover = say("a") }, live.on and { name = "b", width = 100, height = 50, on_hover = say("b") })");
    move(10, 10);
    EXPECT_EQ(log(), "a true;");
    move(20, 20);
    EXPECT_EQ(log(), "");
    move(10, 70);
    EXPECT_EQ(log(), "a false; b true;");
    run("live.on = false");
    EXPECT_EQ(log(), "b false;") << "also when it is gone";
    run("live.on = true");
    EXPECT_EQ(log(), "b true;") << "it has come under the mouse";
    push({.type = EventType::CURSOR, .inside = false, .source = Source::MOUSE});
    turn();
    EXPECT_EQ(log(), "b false;");
}

TEST_F(MouseTest, WhatTheGameGets) {
    page(
        R"({ at = { 50, 50 }, width = 100, height = 100, tooltip = "x", on_hover = say("x") }, { at = { 250, 50 }, width = 100, height = 100, on_click = say("click") },
{ at = { 450, 50 }, width = 100, height = 100, on_right_click = say("right") }, { at = { 650, 50 }, width = 100, height = 100, disabled = true, on_click = say("off") })");
    const auto over = [&](f32 x) {
        move(x, 50);
        EXPECT_EQ(Input::i().cursor().over_ui, !isForGame());
        return Input::i().cursor().over_ui;
    };
    EXPECT_FALSE(over(50)) << "a shot over a skill icon is a shot";
    EXPECT_TRUE(over(250));
    EXPECT_TRUE(over(450)) << "also with the other button";
    EXPECT_TRUE(over(650));
    EXPECT_FALSE(over(850));
    run("live.on = false");
    page("{ modal = true, width = 10, height = 10 }");
    EXPECT_TRUE(over(850)) << "the game gets nothing while something modal is open";
    EXPECT_EQ(messages(), "");
}

TEST_F(MouseTest, AReleaseComesBackAlsoWhenSomebodyElseTakesEverythingMeanwhile) {
    page("{ width = 100, height = 100, on_slide = say(\"slide\") }");
    move(50, 50);
    press("mouse_left");
    turn();
    log();
    std::array events{input::Event{.type = EventType::PRESS, .consumed = true, .source = Source::MOUSE_LEFT, .cursor = {50, 50}},
                      input::Event{.type = EventType::RELEASE, .consumed = true, .source = Source::MOUSE_LEFT, .cursor = {50, 50}}};
    UI::i().handle(std::span{events}.first(1));
    EXPECT_EQ(log(), "") << "that press was for somebody else";
    UI::i().handle(std::span{events}.last(1));
    EXPECT_EQ(log(), "slide 0.5 true;");
}

TEST_F(MouseTest, AClickBesideWhatIsModal) {
    page(R"({ name = "under", at = "top_left", width = 100, height = 100, on_click = say("under") },
{ modal = true, at = "center", width = 100, height = 100, on_outside = say("outside"), on_click = say("inside"), { name = "out", at = "right_of", width = 50, height = 50 } })");
    test_->wait(0.4F);
    move(10, 10);
    press("mouse_left");
    turn();
    EXPECT_EQ(log(), "") << "a click ends with the release";
    release("mouse_left");
    turn();
    EXPECT_EQ(log(), "outside;") << "and nothing below it gets anything";
    press("mouse_right");
    turn();
    release("mouse_right");
    turn();
    EXPECT_EQ(log(), "outside;");
    const vec2f inside = test_->rect("out").center();
    move(inside.x, inside.y);
    press("mouse_left");
    turn();
    release("mouse_left");
    turn();
    EXPECT_EQ(log(), "") << "something of it is there";
    press("mouse_left");
    turn();
    move(10, 10);
    release("mouse_left");
    turn();
    EXPECT_EQ(log(), "");
}

TEST_F(MouseTest, TheWheelMovesTheNearestAreaThatStillCan) {
    page(R"({ name = "outer", width = 300, height = 200, scroll = "y",
	{ name = "inner", width = 200, height = 100, scroll = "y", { name = "x", width = 150, height = 150, on_click = say("x") } }, { width = 10, height = 500 } })");
    move(20, 20);
    wheel(-1);
    turn(0.05F);
    EXPECT_NEAR(scrolled("inner").y, 50.0F * 0.75F, 1e-3F) << "it glides there in a tenth of a second";
    turn(0.05F);
    EXPECT_EQ(scrolled("inner").y, 50.0F) << "there is no more";
    wheel(-1);
    turn(0.1F);
    EXPECT_EQ(scrolled("inner").y, 50.0F);
    EXPECT_EQ(scrolled("outer").y, 100.0F);
    wheel(0.5F);
    turn(0.1F);
    EXPECT_EQ(scrolled("outer").y, 50.0F) << "the inner one is not under the mouse any more";
    wheel(-1);
    wheel(-1);
    turn(0.05F);
    wheel(-1);
    turn(0.1F);
    turn(0.1F);
    EXPECT_EQ(scrolled("outer").y, 350.0F) << "steps add up while it glides";
}

TEST_F(MouseTest, AnAreaThatGlidesStaysInItsContent) {
    start();
    eval("live.height = 1000");
    page(R"({ name = "area", width = 100, height = 100, scroll = "y", { width = 50, height = live.height } })");
    move(50, 50);
    wheel(-5);
    test_->wait(0.2F);
    EXPECT_EQ(scrolled("area").y, 500.0F);
    wheel(1);
    turn();
    run("live.height = 200");
    EXPECT_EQ(scrolled("area").y, 100.0F);
    turn(0.01F);
    EXPECT_EQ(scrolled("area").y, 100.0F);
}

TEST_F(MouseTest, AnAreaThatOnlyMovesSideways) {
    page(
        R"({ name = "x", dir = "row", width = 300, height = 100, scroll = "x", { width = 1000, height = 50 } }, { name = "y", width = 300, height = 100, scroll = "y", { width = 50, height = 500 } })");
    move(20, 20);
    wheel(-1);
    turn(0.1F);
    EXPECT_EQ(scrolled("x"), (vec2f{100, 0}));
    wheel(1, Source::WHEEL_X);
    turn(0.1F);
    EXPECT_EQ(scrolled("x"), (vec2f{200, 0}));
    move(20, 120);
    wheel(1, Source::WHEEL_X);
    turn(0.1F);
    EXPECT_EQ(scrolled("y"), vec2f{});
}

TEST_F(MouseTest, TheGameGetsTheWheelWhereNothingScrolls) {
    page(
        R"({ name = "area", width = 100, height = 100, scroll = "y", { width = 50, height = 500 } }, { width = 100, height = 100, scroll = "y", { width = 50, height = 50 } })");
    const auto is_for_game = [&](f32 y) {
        move(20, y);
        wheel(1);
        turn();
        return Input::i().value(Source::WHEEL).x != 0.0F;
    };
    EXPECT_FALSE(is_for_game(20)) << "it is at its beginning, but the camera should not zoom by accident";
    EXPECT_TRUE(is_for_game(120));
    EXPECT_TRUE(is_for_game(400));
}

TEST_F(MouseTest, AFreeAreaIsPulledAndThenNothingIsClicked) {
    page(
        R"({ name = "map", width = 400, height = 400, scroll = "free", { name = "node", first = true, at = { 200, 200 }, width = 100, height = 100, on_click = say("node") },
	{ at = { 1000, 1000 }, width = 100, height = 100 } })");
    const vec2f begin = test_->rect("node").center();
    move(begin.x, begin.y);
    press("mouse_left");
    turn();
    move(begin.x + 5, begin.y);
    EXPECT_EQ(test_->rect("node").center(), begin) << "a hand shakes";
    move(begin.x + 40, begin.y - 30);
    EXPECT_EQ(test_->rect("node").center(), begin + vec2f(40, -30)) << "the place under the mouse stays there";
    EXPECT_TRUE(UI::i().moving());
    move(5000, begin.y - 30);
    move(begin.x + 40, begin.y - 30);
    EXPECT_NEAR(test_->rect("node").center().x, begin.x + 40, 1e-2F) << "also after it could not follow";
    release("mouse_left");
    turn();
    EXPECT_EQ(log(), "");
    press("mouse_left");
    turn();
    release("mouse_left");
    turn();
    EXPECT_EQ(log(), "node;");
}

TEST_F(MouseTest, TheWheelZoomsAroundTheMouse) {
    start();
    eval("live.width = 100");
    page(
        R"({ name = "map", width = 400, height = 400, scroll = "free", zoom = { 0.5, 2 }, { name = "a", at = { 100, 100 }, width = 50, height = 50, first = true },
	{ name = "b", at = { 900, 900 }, width = live.width, height = 100 } })");
    EXPECT_EQ(test_->rect("a").center(), (vec2f{200, 200})) << "it begins with `first` in the middle";
    move(200, 200);
    wheel(1);
    turn();
    EXPECT_NEAR(test_->rect("a").width(), 50.0F * 1.15F, 1e-3F);
    EXPECT_NEAR(test_->rect("a").center().x, 200.0F, 1e-2F);
    wheel(20);
    turn();
    turn();
    EXPECT_NEAR(test_->rect("a").width(), 100.0F, 1e-3F);
    run("live.width = 200");
    EXPECT_NEAR(test_->rect("b").width(), 400.0F, 1e-3F) << "another table changes nothing about that";
    wheel(-40);
    turn();
    turn();
    EXPECT_NEAR(test_->rect("a").width(), 25.0F, 1e-3F);
}

TEST_F(MouseTest, TheBarOfAnAreaCanBePulled) {
    page(R"({ name = "area", width = 200, height = 100, scroll = "y", { name = "x", width = 200, height = 400, on_click = say("x") } })");
    const auto bar = ui::scrollBar(UI::i().tree_[TestUI::find("area")], 1).value_or(ui::Box{});
    EXPECT_EQ(bar.pos, (vec2f{194, 0}));
    EXPECT_EQ(bar.size, (vec2f{6, 25}));
    move(197, 10);
    EXPECT_EQ(test_->pointed(), "") << "the bar lies over it";
    EXPECT_TRUE(Input::i().cursor().over_ui);
    press("mouse_left");
    turn();
    move(150, 10 + 37.5F);
    EXPECT_NEAR(scrolled("area").y, 150.0F, 1e-2F) << "half of the way of the bar is half of the way of the content";
    move(150, 900);
    EXPECT_EQ(scrolled("area").y, 300.0F);
    release("mouse_left");
    turn();
    EXPECT_EQ(log(), "");
}

TEST_F(MouseTest, WhatIsCutOffCannotBeClicked) {
    page(
        R"({ name = "area", width = 100, height = 50, scroll = "y", { name = "x", width = 50, height = 200, on_click = say("x") } }, { name = "below", width = 100, height = 50, on_click = say("below") })");
    move(10, 70);
    EXPECT_EQ(test_->pointed(), "below");
    move(10, 30);
    EXPECT_EQ(test_->pointed(), "x");
}

TEST_F(MouseTest, AnAreaInAnAreaIsCutOffByBoth) {
    page(R"({ name = "outer", width = 100, height = 100, radius = 20, scroll = "y", { height = 80, width = 10 },
	{ name = "inner", width = 100, height = 60, radius = 10, scroll = "y", { name = "x", width = 90, height = 200, on_click = say("x") } }, { height = 80, width = 10 } })");
    move(50, 90);
    EXPECT_EQ(test_->pointed(), "x");
    move(50, 110);
    EXPECT_EQ(test_->pointed(), "");

    const auto& part = *UI::i().stage_.parts().front();
    const auto& inner = part.clips[item("x").clip];
    EXPECT_EQ(inner.box.size, (vec2f{100, 60}));
    EXPECT_EQ(inner.seen.size, (vec2f{100, 20}));
    EXPECT_EQ(inner.radius, 10.0F);
    const auto& outer = part.clips[inner.outer];
    EXPECT_EQ(outer.box.size, (vec2f{100, 100}));
    EXPECT_EQ(outer.radius, 20.0F);
    EXPECT_EQ(outer.outer, 0U);
}

TEST_F(MouseTest, WithAnotherSizeOfTheUI) {
    page(R"({ at = { 500, 300 }, name = "x", width = 100, height = 100, on_click = say("x") })", "width = 1000, height = 600");
    test_->resize({3840, 2160});
    move(1000, 600);
    EXPECT_EQ(test_->pointed(), "x");
    std::ignore = UI::i().scale_.set(0.7F);
    test_->resize({1280, 720});
    move(500, 300);
    EXPECT_EQ(test_->pointed(), "");
    move(500 * 0.7F * 2 / 3, 300 * 0.7F * 2 / 3);
    EXPECT_EQ(test_->pointed(), "x");
    std::ignore = UI::i().scale_.set(1.5F);
    turn();
    turn();
    EXPECT_EQ(test_->pointed(), "") << "the mouse has not moved, but everything else";
}

TEST_F(MouseTest, AHandlerIsCalledWithTheNewestTable) {
    page(R"({ name = "x", width = 100, height = 100, on_click = say(live.n) })");
    eval("live.n = 'first'");
    move(10, 10);
    eval("live.n = 'second'");
    press("mouse_left");
    release("mouse_left");
    turn();
    EXPECT_EQ(log(), "second;");
}

TEST_F(MouseTest, APressFindsWhatIsThereNow) {
    page(R"({ name = live.n, width = 100, height = 100, on_click = say(live.n) })");
    run("live.n = 'first'");
    move(10, 10);
    eval("live.n = 'second'");  // Another name is another element.
    press("mouse_left");
    turn();
    release("mouse_left");
    turn();
    EXPECT_EQ(log(), "second;");
}

TEST_F(MouseTest, ASliderIsDoneOnceAlsoWhenThatOpensSomething) {
    page(R"({ name = "slider", width = 100, height = 20, on_slide = function(part, done) if done then log("done")() live.ask = true end end },
	live.ask and { name = "question", modal = true, width = 100, height = 100 })");
    eval("live.ask = false");
    move(50, 10);
    press("mouse_left");
    turn();
    release("mouse_left");
    turn();
    EXPECT_TRUE(has("question"));
    EXPECT_EQ(log(), "done;");
}

TEST_F(MouseTest, AnAreaThatBeginsAgainWhileItGlides) {
    start();
    eval("live.filter = 1");
    page(R"({ name = "area", width = 100, height = 100, scroll = "y", scroll_reset = live.filter, { width = 50, height = 1000 } })");
    move(50, 50);
    wheel(-3);
    turn(0.03F);
    EXPECT_GT(scrolled("area").y, 0.0F);
    eval("live.filter = 2");
    turn(0.03F);
    turn(0.03F);
    test_->wait(0.2F);
    EXPECT_EQ(scrolled("area").y, 0.0F);
}

TEST_F(MouseTest, ABarIsPulledWhileItsAreaGlides) {
    page(R"({ name = "area", width = 100, height = 100, scroll = "y", { width = 50, height = 1000 } })");
    move(97, 5);
    wheel(-1);
    turn(0.01F);
    const f32 before = scrolled("area").y;
    press("mouse_left");
    move(97, 5.1F);
    EXPECT_NEAR(scrolled("area").y, before, 5.0F) << "it stays under the mouse";
}

TEST_F(MouseTest, NothingOutsideOfSomethingDisabled) {
    page(R"({ name = "x", modal = true, disabled = true, width = 100, height = 100, on_outside = say("outside") })");
    move(5, 5);
    for (const auto* const button : {"mouse_left", "mouse_right"}) {
        press(button);
        turn();
        release(button);
        turn();
    }
    EXPECT_EQ(log(), "");
}
