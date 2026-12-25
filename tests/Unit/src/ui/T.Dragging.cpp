#include <gtest/gtest.h>
#include <spdlog/fmt/fmt.h>

#include <string>
#include <string_view>

#include "UITest.h"
#include "mle/input/Input.h"
#include "mle/ui/Stage.h"
#include "mle/ui/UI.h"
#include "mle/utils/Types.h"

using input::EventType;
using input::Source;

namespace {
/// Four boxes in a row, and a thing in the first one. The game says in live.free which of them take it.
class DraggingTest : public UITest {
  protected:
    void SetUp() override {
        write("test/boxes.lua", R"(return ui.component(function()
	local drag, place = live.drag, live.place
	return {
		name = "page", modal = live.modal, at = "top_left", width = 600, height = 300, dir = "row", align = "top_left",
		accepts = live.free and function(item, box) return live.free[box] end, on_drop = function(item, box) live.place = box live.log = live.log .. item.id .. " to " .. box .. "; " end,
		ui.each({ 1, 2, 3, 4 }, function(i)
			return {
				name = "box " .. i, width = 100, height = 100, drop = i, background = drag and drag.over == i and (drag.ok and "green500" or "red500"), on_hover = function(inside) live.hovers = live.hovers + (inside and 1 or -1) end,
				place == i and { name = "thing", at = "right", width = 40, height = 20, drag = { id = "thing" }, grab = live.grab, on_right_click = function() end },
			}
		end),
		{ name = "other", width = 50, height = 50, on_click = function() end },
	}
end))");
        write("test/question.lua", "return ui.component(function() return { modal = true, width = 9, height = 9 } end)");
    }
    void open(bool modal) {
        start();
        eval(fmt::format("live.place = 1 live.free = false live.log = '' live.modal = {} live.grab = false live.hovers = 0", modal));
        test_->open("test/boxes");
        if (!modal) {
            move(550, 280);
        }
    }
    static void move(f32 x, f32 y) {
        push({.type = EventType::CURSOR, .source = Source::MOUSE, .cursor = {x, y}, .value = vec2f{x, y} - Input::i().cursor().pos});
        turn();
    }
    /// The mouse takes the thing, which hangs at (30, 10) then.
    void pickUp() {
        const vec2f middle = test_->rect("thing").center();
        move(middle.x, middle.y);
        press("mouse_left");
        turn();
        move(middle.x + 10, middle.y);
    }
    std::string drag() { return eval("live.drag"); }
    static bool isCarried() { return !UI::i().stage_.parts().empty() && UI::i().stage_.parts().back()->kind == ui::Stage::Part::Kind::DRAGGED; }
};
}  // namespace

TEST_F(DraggingTest, WithTheMouse) {
    open(false);
    pickUp();
    EXPECT_EQ(drag(), "{ item = { id = \"thing\" }, ok = true, over = 1 }");
    turn();
    ASSERT_TRUE(isCarried());
    move(150, 50);
    EXPECT_EQ(drag(), "{ item = { id = \"thing\" }, ok = true, over = 2 }");
    turn();
    EXPECT_EQ(test_->rect("thing").center(), (vec2f{150, 50})) << "it hangs at the mouse";
    EXPECT_EQ(test_->rect("box 1").size(), (vec2f{100, 100})) << "its place stays free";
    EXPECT_NE(look("box 2").background[0], 0U) << "the page shows where it can lie";
    release("mouse_left");
    turn();
    EXPECT_EQ(eval("live.log"), "\"thing to 2; \"");
    EXPECT_EQ(drag(), "false");
    turn();
    EXPECT_FALSE(isCarried());
    EXPECT_TRUE(ui::boxOf(UI::i().tree_, TestUI::find("thing"), UI::i().screen()).pos.x >= 100.0F);
    EXPECT_EQ(messages(), "");
}

TEST_F(DraggingTest, WhereItDoesNotFitItGoesBack) {
    open(false);
    eval("live.free = { false, false, true, false }");
    pickUp();
    move(150, 50);
    EXPECT_EQ(drag(), "{ item = { id = \"thing\" }, ok = false, over = 2 }");
    release("mouse_left");
    turn();
    EXPECT_EQ(drag(), "false");
    pickUp();
    move(550, 280);
    EXPECT_EQ(drag(), "{ item = { id = \"thing\" }, ok = false, over = false }");
    release("mouse_left");
    turn();
    EXPECT_EQ(eval("live.log"), "\"\"");
    EXPECT_EQ(drag(), "false");
}

TEST_F(DraggingTest, WhatCanLieThereMayChangeMeanwhile) {
    open(false);
    pickUp();
    move(150, 50);
    run("live.free = {}");
    turn();
    EXPECT_EQ(drag(), "{ item = { id = \"thing\" }, ok = false, over = 2 }");
}

TEST_F(DraggingTest, AnotherPointCanHangAtTheMouse) {
    open(false);
    run("live.grab = { 0, 0 }");
    pickUp();
    move(150, 50);
    turn();
    EXPECT_EQ(test_->rect("thing").pos(), (vec2f{150, 50}));
}

TEST_F(DraggingTest, ItHangsThereAsLargeAsItWas) {
    write("test/large.lua",
          "return ui.component(function() return { name = \"all\", width = 400, height = 400, scale = 2, { name = \"thing\", width = 40, height = 20, drag = "
          "1, grab = { 10, 5 } } } end)");
    start();
    test_->open("test/large");
    const vec2f size = test_->rect("thing").size();
    EXPECT_EQ(size, (vec2f{80, 40}));
    pickUp();
    move(500, 500);
    turn();
    EXPECT_EQ(test_->rect("thing").size(), size);
    EXPECT_EQ(test_->rect("thing").pos(), (vec2f{480, 490}));
}

TEST_F(DraggingTest, OnlyPlacesArePointedAtMeanwhile) {
    open(false);
    pickUp();
    const vec2f other = test_->rect("other").center();
    move(other.x, other.y);
    EXPECT_EQ(test_->pointed(), "");
    release("mouse_left");
    turn();
    turn();
    EXPECT_EQ(test_->pointed(), "other");
    EXPECT_EQ(eval("live.hovers"), "0") << "and on_hover comes in pairs there too";
}

TEST_F(DraggingTest, WithAPad) {
    open(true);
    EXPECT_EQ(test_->pointed(), "box 1") << "it has an on_hover";
    test_->press("ui.right");
    EXPECT_EQ(test_->pointed(), "thing");
    test_->press("ui.accept");
    EXPECT_EQ(test_->pointed(), "box 2") << "the nearest place, and not the one that it was in";
    EXPECT_EQ(drag(), "{ item = { id = \"thing\" }, ok = true, over = 2 }");
    EXPECT_EQ(test_->rect("thing").center(), test_->rect("box 2").center()) << "it hangs over that place";
    test_->press("ui.right");
    EXPECT_EQ(test_->pointed(), "box 3");
    test_->press("ui.accept");
    EXPECT_EQ(eval("live.log"), "\"thing to 3; \"");
    EXPECT_EQ(drag(), "false");
    EXPECT_EQ(test_->pointed(), "thing") << "it is still chosen, although it is another element";
    EXPECT_EQ(messages(), "");
}

TEST_F(DraggingTest, APadGoesToWhatAcceptsItAndKeepsItOtherwise) {
    open(true);
    eval("live.free = { false, false, false, true }");
    test_->press("ui.right");
    test_->press("ui.accept");
    EXPECT_EQ(test_->pointed(), "box 4");
    test_->press("ui.left");
    EXPECT_EQ(test_->pointed(), "box 3");
    test_->press("ui.accept");
    EXPECT_EQ(drag(), "{ item = { id = \"thing\" }, ok = false, over = 3 }") << "it is still there";
    test_->press("ui.back");
    EXPECT_EQ(drag(), "false");
    EXPECT_EQ(test_->pointed(), "thing");
    EXPECT_EQ(eval("live.log"), "\"\"");
}

TEST_F(DraggingTest, BackPutsItBackForTheMouseToo) {
    open(true);
    pickUp();
    move(150, 50);
    test_->press("escape");
    EXPECT_EQ(drag(), "false");
    release("mouse_left");
    turn();
    EXPECT_EQ(eval("live.log"), "\"\"");
}

TEST_F(DraggingTest, ItEndsWhateverHappens) {
    const auto carry = [&] {
        open(false);
        pickUp();
        move(150, 50);
        EXPECT_NE(drag(), "false");
    };
    carry();
    run("live.place = false");
    turn();
    EXPECT_EQ(drag(), "false") << "the thing is gone";
    release("mouse_left");
    turn();

    carry();
    test_->screens_.clear();
    turn();
    turn();
    EXPECT_EQ(drag(), "false") << "its page is gone";

    carry();
    push({.type = EventType::RELEASE});
    turn();
    EXPECT_EQ(drag(), "false") << "another window has the focus";
    EXPECT_EQ(eval("live.log"), "\"\"") << "and nothing was dropped";

    carry();
    const auto question = UI::i().open("test/question");
    turn();
    turn();
    EXPECT_EQ(drag(), "false") << "something modal has opened";
    release("mouse_left");
    turn();
    EXPECT_EQ(eval("live.log"), "\"\"");
}

TEST_F(DraggingTest, AHandlerMayDestroyEverythingItStandsOn) {
    for (const auto* code : {"live.place = false", "ui.close()", "live.place = false error('x')", "ui.close() ui.open('test/boxes')", "G.reload()"}) {
        for (const auto* handler : {"accepts", "on_drop"}) {
            SCOPED_TRACE(fmt::format("{} in {}", code, handler));
            write("test/page.lua", fmt::format(R"(return ui.component(function() return {{ modal = true, width = 300, height = 100, dir = "row",
	{} = function() {} return true end, {}
	live.place and {{ name = "thing", width = 40, height = 40, drag = 1 }}, {{ name = "there", width = 40, height = 40, drop = 1 }} }} end))",
                                               handler, code, std::string_view{handler} == "accepts" ? "on_drop = function() end," : ""));
            start();
            test_->function("reload", [&] { reload(); });
            eval("live.place = 1 live.free = false live.log = '' live.modal = true live.grab = false live.hovers = 0");
            test_->open("test/page");
            test_->press("ui.accept");
            test_->press("ui.accept");
            EXPECT_TRUE(drag() == "false" || std::string_view{handler} == "accepts") << drag();
            test_->press("ui.back");
            EXPECT_EQ(drag(), "false");
        }
    }
}

TEST_F(DraggingTest, NothingLiesOnSomethingDisabled) {
    write("test/two.lua",
          R"(return ui.component(function() return { modal = live.modal, at = "top_left", dir = "row", on_drop = function(item, box) live.log = box end,
	{ name = "thing", width = 50, height = 50, drag = "thing" }, { name = "a", width = 50, height = 50, drop = "a", disabled = true }, { name = "b", width = 50, height = 50, drop = "b" } } end))");
    for (const bool modal : {false, true}) {
        start();
        eval(fmt::format("live.log = '' live.modal = {}", modal));
        test_->open("test/two");
        test_->drag("thing", "a");
        EXPECT_EQ(eval("live.log"), "\"\"");
        test_->drag("thing", "b");
        EXPECT_EQ(eval("live.log"), "\"b\"");
    }
    UI::i().pointing_->useKeys(true);
    UI::i().pointing_->point(UI::i().tree_.idOf(TestUI::find("thing")));
    test_->wait(0.05F);
    ASSERT_EQ(test_->pointed(), "thing");
    test_->press("ui.accept");
    ASSERT_TRUE(isCarried());
    EXPECT_EQ(test_->pointed(), "b") << "a pad does not even go there";
}

/// The game changes something in the slot under the mouse, so its table is a new one.
TEST_F(DraggingTest, LiveDragHasTheNewestTables) {
    write("test/slots.lua", R"(return ui.component(function() local drag = live.drag return { at = "top_left", dir = "row", on_drop = function() end,
	{ name = "thing", width = 50, height = 50, drag = { id = 1 } }, { name = "slot", width = 50, height = 50, drop = live.slot, opacity = drag and drag.over == live.slot and 1 or 0.5 } } end))");
    start();
    eval("live.slot = { id = 1, locked = false }");
    test_->open("test/slots");
    move(25, 25);
    press("mouse_left");
    turn();
    move(40, 25);
    move(75, 25);
    turn();
    EXPECT_EQ(look("slot").opacity, 1.0F);
    run("live.slot = { id = 1, locked = true }");
    turn();
    EXPECT_EQ(look("slot").opacity, 1.0F);
    const auto runs = UI::i().core_->call<u32>("update");
    test_->wait(0.2F);
    EXPECT_EQ(UI::i().core_->call<u32>("update"), runs) << "it is told only once";
}

/// Two empty slots look the same, but only one of them is under the cursor.
TEST_F(DraggingTest, PlacesWithEqualTables) {
    write("test/slots.lua", R"(return ui.component(function() local drag = live.drag return { at = "top_left", dir = "row", on_drop = function() end,
	{ name = "thing", width = 50, height = 50, drag = "thing" },
	ui.each({ 1, 2 }, function(i) return { name = "slot " .. i, width = 50, height = 50, drop = live.slots[i], opacity = drag and drag.over == live.slots[i] and 1 or 0.5 } end) } end))");
    start();
    eval("live.slots = { { skill = false }, { skill = false } }");
    test_->open("test/slots");
    move(25, 25);
    press("mouse_left");
    turn();
    move(40, 25);
    move(75, 25);
    turn();
    EXPECT_EQ(look("slot 1").opacity, 1.0F);
    move(125, 25);
    turn();
    EXPECT_EQ(look("slot 1").opacity, 0.5F);
    EXPECT_EQ(look("slot 2").opacity, 1.0F);
}

TEST_F(DraggingTest, AStickDoesNotTakeItFromTheMouse) {
    open(true);
    const vec2f middle = test_->rect("thing").center();
    move(middle.x, middle.y);
    press("mouse_left");
    turn();
    move(middle.x + 10, middle.y);
    move(middle.x + 10, middle.y + 400);
    push({.type = EventType::AXIS, .source = Source::PAD_RSTICK, .value = {0.0F, 1.0F}});
    turn();
    release("mouse_left");
    turn();
    EXPECT_EQ(eval("live.log"), "\"\"") << "nothing was under the mouse";
    EXPECT_EQ(drag(), "false");
}

TEST_F(DraggingTest, AWindowWithACoverIsCarriedAsAWhole) {
    write("test/window.lua",
          "return ui.component(function() return { name = \"w\", modal = \"black/50\", at = \"top_left\", width = 90, height = 50, drag = \"window\" } end)");
    start();
    test_->open("test/window");
    move(20, 20);
    press("mouse_left");
    turn();
    move(40, 20);
    ASSERT_TRUE(isCarried());
    for (const auto* const part : UI::i().stage_.parts()) {
        EXPECT_FALSE(part->items.empty());
        EXPECT_TRUE(part->kind != ui::Stage::Part::Kind::MODAL || part->items[0].look.opacity == 1.0F);
    }
}
