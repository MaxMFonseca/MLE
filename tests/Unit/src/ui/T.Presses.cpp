#include <gtest/gtest.h>
#include <spdlog/fmt/fmt.h>

#include <string>
#include <string_view>

#include "UITest.h"
#include "mle/input/Input.h"
#include "mle/ui/UI.h"
#include "mle/utils/Types.h"

using input::EventType;
using input::Source;

namespace {
/// Accept, back and all other actions, and who gets them. log(text) is a handler that writes into live.log.
class PressesTest : public UITest {
  protected:
    void SetUp() override {
        write("test/log.lua", "return function(text) return function() live.log = live.log .. text .. \" \" end end");
        write("input.lua", R"(return {
	game = { dash = "space, pad:a", inventory = "i, pad:back", shoot = "mouse_left, pad:rt" },
	ui = { sort = "r, pad:l3" },
})");
        start();
        eval("live.log = '' live.on = true live.open = false");
        game_ = Input::i().pushContext("game");
    }
    void TearDown() override {
        game_.reset();
        UITest::TearDown();
    }

    void page(const std::string& elements, const std::string& keys = "") {
        screen(
            fmt::format("local log = require(\"test/log\")\nreturn ui.component(function() return {{ name = \"page\", modal = true, width = 900, height = 600, "
                        "{} {} }} end)",
                        keys, elements));
    }
    std::string log() {
        const auto text = eval("live.log");
        eval("live.log = ''");
        return text == "\"\"" ? "" : text.substr(1, text.size() - 3);
    }

    input::ContextHnd game_;
};
}  // namespace

TEST_F(PressesTest, AcceptAndAltAreTheTwoMouseButtons) {
    page(
        "{ name = \"x\", width = 50, height = 50, on_click = log(\"click\"), on_right_click = log(\"right\"), { name = \"in\", width = 9, height = 9, tooltip "
        "= \"a\", first = true } }");
    test_->press("ui.accept");
    test_->press("ui.alt");
    EXPECT_EQ(log(), "click right");
    test_->press("ui.right");
    test_->press("ui.accept");
    test_->press("ui.alt");
    EXPECT_EQ(log(), "click right") << "of the nearest one around it";
}

/// A world starts, pushes its context, and opens its first page. The button for "accept" is "dash" in the game.
TEST_F(PressesTest, APageLiesOverWhatTheGamePushesLater) {
    page("{ name = \"x\", width = 50, height = 50, on_click = log(\"click\") }");
    game_ = Input::i().pushContext("game");
    test_->press("pad:a");
    EXPECT_EQ(log(), "click");
    EXPECT_FALSE(Input::i().action("game.dash").pressed());

    test_->close("test/page");
    test_->update();
    Input::i().push({.type = EventType::PRESS, .source = Source::PAD_A});
    test_->update();
    EXPECT_TRUE(Input::i().action("game.dash").down) << "without a page the game has it again";
}

TEST_F(PressesTest, OnActionIsAskedFromTheInsideToTheOutside) {
    page(R"({ on_action = { ["ui.next_tab"] = log("outer"), ["ui.accept"] = log("accept") }, { name = "x", width = 50, height = 50, on_click = log("click"),
	on_action = { ["ui.next_tab"] = live.on and log("inner") } } })");
    test_->press("ui.next_tab");
    test_->press("ui.accept");
    EXPECT_EQ(log(), "inner accept") << "on_action comes before on_click";
    run("live.on = false");
    test_->press("ui.next_tab");
    EXPECT_EQ(log(), "outer");
}

TEST_F(PressesTest, AfterThatEverythingElseIsAsked) {
    page(
        R"({ on_action = { ["ui.next_tab"] = log("first"), ["ui.accept"] = log("accept") } }, { on_action = { ["ui.next_tab"] = log("last"), ["ui.back"] = log("back") } },
	{ name = "x", width = 50, height = 50, on_click = log("click") })",
        "on_back = log(\"on_back\"),");
    test_->press("ui.next_tab");
    EXPECT_EQ(log(), "last") << "the last painted one first";
    test_->press("ui.accept");
    EXPECT_EQ(log(), "click") << "but accept belongs to what is chosen";
    test_->press("ui.back");
    EXPECT_EQ(log(), "back") << "before on_back";
}

TEST_F(PressesTest, BackIsForTheLastPaintedOneThatHasOne) {
    page("{ on_back = log(\"list\"), live.on and { on_back = log(\"detail\") } }, { name = \"x\", width = 9, height = 9, on_click = log(\"x\") }",
         "on_back = log(\"page\"),");
    test_->press("ui.back");
    EXPECT_EQ(log(), "detail");
    run("live.on = false");
    test_->press("ui.back");
    EXPECT_EQ(log(), "list");
}

TEST_F(PressesTest, ActionsThatAGameAddsAndThoseOfTheGame) {
    page("{ name = \"x\", width = 50, height = 50, on_click = log(\"x\") }",
         "on_action = { [\"ui.sort\"] = log(\"sort\"), [\"game.inventory\"] = function() ui.close() end },");
    test_->press("ui.sort");
    EXPECT_EQ(log(), "sort");
    press("space");
    turn();
    EXPECT_FALSE(Input::i().action("game.dash").pressed());
    release("space");
    press("i");
    turn();
    EXPECT_FALSE(has("page")) << "who opens a page with I closes it with I";
    EXPECT_FALSE(Input::i().action("game.inventory").pressed()) << "and does not open it again with the same press";
    release("i");
    turn();
    press("i");
    turn();
    EXPECT_TRUE(Input::i().action("game.inventory").pressed());
    EXPECT_EQ(messages(), "");
}

TEST_F(PressesTest, TheOuterComponentDecidesAboutASingleAction) {
    screen(R"(local log = require("test/log")
local tabs = ui.component(function() return { name = "x", width = 50, height = 50, on_click = log("click"), on_action = { ["ui.next_tab"] = log("next"), ["ui.previous_tab"] = log("previous") } } end)
return ui.component(function() return { modal = true, tabs{ on_action = { ["ui.next_tab"] = log("mine") } } } end)
)");
    test_->press("ui.next_tab");
    test_->press("ui.previous_tab");
    EXPECT_EQ(log(), "mine previous");
}

TEST_F(PressesTest, KeysBelongToTheUIOnlyWhileSomethingModalIsOpen) {
    screen(
        "return ui.component(function() return { { name = \"x\", width = 50, height = 50, on_click = function() end }, live.open and { name = \"page\", modal "
        "= true, width = 9, height = 9 } } end)");
    const auto dashes = [&] {
        press("pad:a");
        turn();
        const bool ret = Input::i().action("game.dash").pressed();
        release("pad:a");
        turn();
        return ret;
    };
    EXPECT_TRUE(dashes()) << "a HUD has no keys";
    EXPECT_EQ(test_->pointed(), "");
    run("live.open = true");
    EXPECT_FALSE(dashes());
    run("live.open = false");
    EXPECT_TRUE(dashes());
}

TEST_F(PressesTest, AKeyThatIsHeldWhenAPageOpensOrClosesIsNoPress) {
    const char* const code =
        "local log = require(\"test/log\") return ui.component(function() return { live.open and { name = \"page\", modal = true, width = 9, height = 9, "
        "on_click = "
        "function() live.open = false log(\"click\")() end } } end)";
    screen(code);
    press("pad:a");
    turn();
    run("live.open = true");
    test_->wait(1.0F);
    EXPECT_EQ(log(), "") << "it was held for the game";
    release("pad:a");
    turn();
    press("pad:a");
    turn();
    EXPECT_EQ(log(), "click");
    turn();
    EXPECT_FALSE(has("page"));
    test_->wait(0.5F);
    EXPECT_FALSE(Input::i().action("game.dash").down) << "and now it was held for the page";
}

TEST_F(PressesTest, WhatTheGameOpensTakesNoPressAtFirst) {
    screen(R"(local log = require("test/log")
return ui.component(function() return { live.open and { name = "choice", modal = true, width = 100, height = 100, on_click = log("click"), on_right_click = log("alt"), on_outside = log("outside"),
	on_back = log("back") } } end))");
    eval("live.open = true");
    turn();
    const auto tap = [&](std::string_view key) {
        press(key);
        turn(0.01F);
        release(key);
        turn(0.01F);
    };
    push({.type = EventType::CURSOR, .source = Source::MOUSE, .cursor = {960, 540}, .value = {100, 100}});
    for (int i = 0; i < 4; ++i) {
        tap("pad:a");
        tap("pad:x");
        tap("mouse_left");
    }
    EXPECT_EQ(log(), "") << "after 0.24 seconds";
    tap("pad:b");
    EXPECT_EQ(log(), "back") << "who wants to leave can do that";
    test_->wait(0.1F);
    tap("mouse_left");
    EXPECT_EQ(log(), "click");
    tap("pad:a");
    EXPECT_EQ(log(), "click") << "the page is the only control";
}

/// The last enemy dies from a shot, and at once there is a choice.
TEST_F(PressesTest, AShotIsNoPressForThePageThatFollows) {
    screen(R"(local log = require("test/log")
return ui.component(function() return { live.open and { name = "choice", modal = true, width = 100, height = 100, on_click = log("click") } } end))");
    push({.type = EventType::CURSOR, .source = Source::MOUSE, .cursor = {960, 540}, .value = {100, 100}});
    turn();
    press("mouse_left");
    Input::i().begin();
    UI::i().handle(Input::i().events());
    Input::i().update(0.01F);
    EXPECT_TRUE(Input::i().action("game.shoot").down);
    eval("live.open = true");  // In the update of the game
    Input::i().end();
    UI::i().update(0.01F);
    release("mouse_left");
    turn();
    press("mouse_left");
    turn();
    release("mouse_left");
    turn();
    EXPECT_EQ(log(), "");
    test_->wait(0.3F);
    test_->click("choice");
    EXPECT_EQ(log(), "click");
}

/// A row looks different when it is chosen, and becomes another element with that.
TEST_F(PressesTest, WhatIsChosenIsReplacedByItsOwnHandler) {
    start();
    eval("live.log = '' live.gone = false live.on = true");
    page(R"({ gap = 5, on_action = { ["ui.next_tab"] = log("tab") }, not live.gone and { name = "first", width = 50, height = 50, on_click = log("a") },
	ui.each({ 1, 2, 3 }, function(i)
		local row = { name = i, width = 50, height = 50, on_click = log("row"), on_hover = function(inside) live.over = inside and i end }
		return { live.over == i and { on_action = { ["ui.next_tab"] = log("in") }, row } or row }
	end) })",
         "live.over and nil,");
    for (int i = 0; i < 4; ++i) {
        eval("live.gone = not live.gone");
        press("pad:right");
        turn();
        release("pad:right");
        turn();
        test_->press("ui.up");
        test_->press("ui.up");
    }
    EXPECT_NE(test_->pointed(), "");
}

TEST_F(PressesTest, WhatThePlayerOpensTakesAPressAtOnce) {
    screen(R"(local log = require("test/log")
return ui.component(function() return { modal = true, width = 100, height = 100, { name = "open", width = 50, height = 50, on_click = function() live.open = true end },
	live.open and { modal = true, name = "page", width = 100, height = 100, on_click = log("click") } } end))");
    test_->wait(0.5F);
    press("pad:a");
    turn(0.01F);
    release("pad:a");
    press("pad:a");
    turn(0.01F);
    turn(0.01F);
    EXPECT_EQ(log(), "click");
}

TEST_F(PressesTest, WhatStillComesInTakesNoPress) {
    screen(R"(local log = require("test/log")
return ui.component(function() return { modal = true, width = 400, height = 100, dir = "row", { name = "old", width = 50, height = 50, on_click = log("old") },
	live.open and { enter = { opacity = 0, time = 1 }, first = true, { name = "new", width = 50, height = 50, on_click = log("new") } } } end))");
    test_->wait(0.5F);
    eval("live.open = true");
    turn();
    press("pad:left");
    turn();
    release("pad:left");
    turn();
    const auto accept = [&] {
        press("pad:a");
        turn(0.01F);
        release("pad:a");
        turn(0.01F);
        return log();
    };
    EXPECT_EQ(accept(), "old");
    press("pad:right");
    turn();
    release("pad:right");
    turn();
    EXPECT_EQ(test_->pointed(), "new");
    EXPECT_EQ(accept(), "");
    test_->wait(1.0F);
    EXPECT_EQ(accept(), "new");
}

TEST_F(PressesTest, TheNewestPageIsTheOneThatIsUsed) {
    for (const auto* name : {"a", "b"}) {
        write(fmt::format("test/{}.lua", name), fmt::format("local log = require(\"test/log\") return ui.component(function() return {{ modal = true, name = "
                                                            "\"{}\", width = 50, height = 50, on_click = log(\"{}\") }} end)",
                                                            name, name));
    }
    start();
    eval("live.log = ''");
    auto a = UI::i().open("test/a");
    const auto b = UI::i().open("test/b");
    test_->wait(0.5F);
    test_->press("ui.accept");
    a = UI::i().open("test/a");
    test_->wait(0.5F);
    test_->press("ui.accept");
    a.close();
    test_->wait(0.5F);
    test_->press("ui.accept");
    EXPECT_EQ(log(), "b a b") << "who is opened again comes to the top";
}

TEST_F(PressesTest, AHeldDirectionGoesOn) {
    page("ui.each({ 1, 2, 3, 4, 5, 6, 7, 8, 9 }, function(i) return { name = i, width = 50, height = 30, on_click = log(i) } end)");
    press("down");
    turn(0.1F);
    EXPECT_EQ(test_->pointed(), "2");
    test_->wait(0.39F + 0.17F);
    EXPECT_EQ(test_->pointed(), "5");
    release("down");
    test_->wait(1.0F);
    EXPECT_EQ(test_->pointed(), "5");
}

TEST_F(PressesTest, AHandlerThatFailsIsToldAndEverythingGoesOn) {
    page(
        "{ name = \"x\", width = 50, height = 50, on_click = function() local a = nil a.b = 1 end, on_action = { [\"ui.sort\"] = function() error(\"oh no\") "
        "end }, on_hover = function(inside) error(\"hover \" .. tostring(inside)) end }");
    EXPECT_EQ(takeMessages(), "test/page.lua:2: test/page > page > x: on_hover: hover true\n");
    test_->press("ui.accept");
    EXPECT_EQ(takeMessages(), "test/page.lua:2: test/page > page > x: on_click: attempt to index local 'a' (a nil value)\n");
    test_->press("ui.sort");
    EXPECT_EQ(takeMessages(), "test/page.lua:2: test/page > page > x: ui.sort: oh no\n");
    test_->press("ui.sort");
    EXPECT_EQ(takeMessages(), "") << "each mistake is told once";
    EXPECT_EQ(test_->pointed(), "x");
}

TEST_F(PressesTest, LabelsFollowTheDevice) {
    page("{ name = \"hint\", text = \"<key:ui.accept>\" }, { name = \"from C\", text = C.input.label(\"ui.accept\") }");
    test_->press("tab");
    EXPECT_EQ(test_->text("hint"), "Enter");
    EXPECT_EQ(test_->text("from C"), "Enter");
    test_->press("pad:lb");
    EXPECT_EQ(test_->text("hint"), "A");
    EXPECT_EQ(test_->text("from C"), "A");
}
