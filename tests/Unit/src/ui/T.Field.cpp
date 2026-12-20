#include <gtest/gtest.h>
#include <spdlog/fmt/fmt.h>

#include <algorithm>
#include <array>
#include <random>
#include <string>
#include <string_view>
#include <utility>

#include "UITest.h"
#include "mle/input/Input.h"
#include "mle/ui/Field.h"
#include "mle/ui/UI.h"
#include "mle/utils/String.h"
#include "mle/utils/Types.h"

using input::EventType;
using input::KeyModFlagBits;
using input::Source;

namespace {
/// A field whose letters are all 10 units wide and 24 high. What it says is in live.text, and `take` decides about every change.
class FieldTest : public UITest {
  protected:
    void open(const std::string& take = "live.text = text", const std::string& keys = "width = 200",
              const std::string& around = "modal = true, width = 600, height = 400") {
        write("test/field.lua", fmt::format(R"(local log = function(text) return function() live.log = live.log .. text .. " " end end
return ui.component(function()
	return {{ name = "page", {}, on_back = log("back"),
		{{ name = "above", width = 50, height = 30, on_click = log("above") }},
		live.on and {{ name = "x", {}, padding = 5, font = "test", field = live.text, on_change = function(text) {} end, on_action = live.actions and {{ ["ui.accept"] = log("accept") }} }},
		{{ name = "below", width = 50, height = 30, on_click = log("below") }},
	}}
end))",
                                            around, keys, take));
        start();
        eval("live.text = '' live.on = true live.log = '' live.actions = false");
        test_->open("test/field");
    }
    void set(const std::string& text) { run(fmt::format("live.text = '{}'", text)); }
    std::string text() {
        const auto quoted = eval("live.text");
        return quoted.substr(1, quoted.size() - 2);
    }
    std::string log() {
        const auto all = eval("live.log");
        eval("live.log = ''");
        return all == "\"\"" ? "" : all.substr(1, all.size() - 3);
    }
    static const ui::Field& field() { return *UI::i().field_; }
    static bool isActive() { return field().isActive(); }
    /// Where the caret is, from the left edge of the letters
    static f32 caret() { return caretPlace().x - 5.0F; }
    /// Below 0 when it cannot be seen
    static vec2f caretPlace() { return field().caret().value_or(ui::Box{.pos{4.0F, -1.0F}}).pos; }
    static std::string selected() { return std::string{field().edit_.selectedText()}; }
    static void key(std::string_view name, input::KeyModFlags mods = {}, char32 letter = 0) {
        const auto source = input::sourceFrom(name).value_or(input::Source::NONE);
        push({.type = EventType::PRESS, .mods = mods, .source = source, .letter = letter});
        push({.type = EventType::RELEASE, .mods = mods, .source = source});
        turn();
    }
    /// To this letter of the field, with the button as it is
    static void move(f32 letter, f32 line = 0.5F) {
        const auto& box = UI::i().tree_[TestUI::find("x")].box;
        const vec2f place = box.pos + vec2f{5.0F + letter * 10.0F, 5.0F + line * 24.0F};
        push({.type = EventType::CURSOR, .source = Source::MOUSE, .cursor = place, .value = place - Input::i().cursor().pos});
        turn();
    }
};
}  // namespace

TEST_F(FieldTest, TypingGoesToTheHandlerAndComesBackFromTheTable) {
    open();
    test_->type("a");
    EXPECT_EQ(text(), "") << "nobody writes in it yet";
    test_->click("x");
    EXPECT_TRUE(isActive());
    test_->type("Hey");
    EXPECT_EQ(text(), "Hey");
    EXPECT_EQ(test_->text("x"), "Hey");
    EXPECT_EQ(caret(), 30.0F);
    key("backspace");
    EXPECT_EQ(text(), "He");
    test_->type("<red500> 日本");
    EXPECT_EQ(text(), "He<red500> 日本") << "no mark counts";
    EXPECT_EQ(test_->text("x"), "He<red500> 日本");
}

TEST_F(FieldTest, TheTableWins) {
    open("if #text <= 5 then live.text = text end");
    test_->click("x");
    test_->type("abcdefgh");
    EXPECT_EQ(text(), "abcde");
    key("left");
    key("left");
    test_->type("X");
    EXPECT_EQ(caret(), 30.0F) << "it stays where it was";
    key("backspace");
    EXPECT_EQ(text(), "abde");
    key("z", KeyModFlagBits::CTRL, 'z');
    EXPECT_EQ(text(), "abcde") << "what was refused is no step of undo";

    open("live.text = text:upper()");
    test_->click("x");
    test_->type("ab");
    key("left");
    test_->type("c");
    EXPECT_EQ(text(), "ACB");
    EXPECT_EQ(caret(), 20.0F);

    open("");
    test_->click("x");
    test_->type("abc");
    EXPECT_EQ(test_->text("x"), "") << "nobody takes it";
    EXPECT_EQ(caret(), 0.0F);
}

TEST_F(FieldTest, TheGameCanChangeTheTextMeanwhile) {
    open();
    test_->click("x");
    test_->type("abcdef");
    set("xy");
    EXPECT_EQ(caret(), 20.0F) << "the nearest place";
    test_->type("z");
    EXPECT_EQ(text(), "xyz");
}

TEST_F(FieldTest, WhatEndsIt) {
    const auto begin = [&](const char* text) {
        open();
        test_->click("x");
        test_->type(text);
        EXPECT_TRUE(isActive());
    };
    begin("a");
    key("enter");
    EXPECT_FALSE(isActive());
    EXPECT_EQ(text(), "a") << "the text stays";
    EXPECT_EQ(log(), "");

    begin("a");
    key("escape");
    EXPECT_FALSE(isActive());
    EXPECT_EQ(text(), "a");
    EXPECT_EQ(log(), "") << "it was not for the page";
    key("escape");
    EXPECT_EQ(log(), "back");

    begin("a");
    test_->click("below");
    EXPECT_FALSE(isActive());
    EXPECT_EQ(log(), "below") << "the click counts too";

    begin("a");
    run("live.on = false");
    EXPECT_FALSE(isActive());
    test_->type("b");
    EXPECT_EQ(text(), "a");

    begin("a");
    key("down");
    EXPECT_FALSE(isActive());
    EXPECT_EQ(test_->pointed(), "below") << "who types uses keys, wherever the mouse is";

    begin("a");
    press("pad:down");
    turn();
    EXPECT_FALSE(isActive()) << "a pad does not type";
}

TEST_F(FieldTest, EnterIsAcceptForOnAction) {
    open();
    run("live.actions = true");
    test_->click("x");
    test_->type("hi");
    key("enter");
    EXPECT_EQ(log(), "accept");
    EXPECT_FALSE(isActive());
}

TEST_F(FieldTest, AcceptBeginsAtTheEnd) {
    open();
    set("abc");
    test_->press("ui.down");
    EXPECT_EQ(test_->pointed(), "x");
    test_->press("ui.accept");
    EXPECT_TRUE(isActive());
    EXPECT_EQ(caret(), 30.0F);
    test_->press("ui.back");
    EXPECT_FALSE(isActive());
    EXPECT_EQ(log(), "") << "the first one only ends it";
}

TEST_F(FieldTest, TheGameGetsNoLetter) {
    write("input.lua", "return { game = { walk = \"w\", save = \"f5\", dash = \"space\" } }");
    open("live.text = text", "width = 200", "width = 600, height = 400");
    const auto game = Input::i().pushContext("game");
    test_->click("x");
    for (const auto& [name, letter] : {std::pair{"w", U'w'}, {"space", U' '}}) {
        push({.type = EventType::PRESS, .source = input::sourceFrom(name).value_or(input::Source::NONE), .letter = letter});
    }
    push({.type = EventType::PRESS, .source = input::sourceFrom("f5").value_or(Source::NONE)});
    turn();
    EXPECT_FALSE(Input::i().action("game.walk").pressed());
    EXPECT_FALSE(Input::i().action("game.dash").pressed());
    EXPECT_TRUE(Input::i().action("game.save").pressed()) << "nobody writes with F5";
    EXPECT_FALSE(Input::i().action("game.walk").down);
}

TEST_F(FieldTest, TheMouseSetsTheCaretAndSelects) {
    open();
    set("hello big world");
    const auto button = [&](bool down, f32 clicks = 1.0F) {
        push({.type = down ? EventType::PRESS : EventType::RELEASE, .source = Source::MOUSE_LEFT, .value = {clicks, 0.0F}});
        turn();
    };
    move(2.4F);
    button(true);
    EXPECT_EQ(caret(), 20.0F);
    move(7.6F);
    EXPECT_EQ(selected(), "llo bi");
    ASSERT_EQ(field().selection().size(), 1U);
    EXPECT_EQ(field().selection()[0].pos.x, 25.0F);
    EXPECT_EQ(field().selection()[0].size, (vec2f{60, 24}));
    button(false);
    move(1.0F);
    EXPECT_EQ(selected(), "llo bi");
    test_->type("y");
    EXPECT_EQ(text(), "heyg world");
    set("hello big world");
    move(7.0F);
    button(true);
    button(false);
    button(true, 2.0F);
    button(false, 2.0F);
    EXPECT_EQ(selected(), "big") << "a double click takes a word";
    move(18.0F);
    button(true);
    button(false);
    EXPECT_EQ(caret(), 150.0F);
}

TEST_F(FieldTest, TheTextMovesSoThatTheCaretIsSeen) {
    open("live.text = text", "width = 110");  // 10 letters
    test_->click("x");
    test_->type("0123456789");
    EXPECT_EQ(caret(), 98.0F) << "the caret needs 2 units";
    test_->type("abcde");
    EXPECT_EQ(caret(), 98.0F);
    EXPECT_EQ(field().placeOf(0).x, 5.0F - 52.0F);
    for (int i = 0; i < 9; ++i) {
        key("left");
    }
    EXPECT_EQ(caret(), 8.0F) << "it only moves as far as it has to";
    key("home");
    EXPECT_EQ(caret(), 0.0F);
    EXPECT_EQ(field().placeOf(0).x, 5.0F);
    key("end");
    for (int i = 0; i < 10; ++i) {
        key("backspace");
    }
    EXPECT_EQ(field().placeOf(0).x, 5.0F) << "no empty room on the right";
}

TEST_F(FieldTest, SeveralLines) {
    open("live.text = text", "width = 110, max_lines = 3");
    test_->click("x");
    test_->type("one two three");
    ASSERT_EQ(field().text().lines().size(), 2U);
    EXPECT_EQ(caretPlace(), (vec2f{55, 29}));
    key("enter");
    EXPECT_TRUE(isActive()) << "it begins a new line";
    test_->type("x");
    EXPECT_EQ(test_->text("x"), "one two three\nx");
    EXPECT_EQ(caretPlace(), (vec2f{15, 53}));
    EXPECT_EQ(test_->rect("x").height(), 3 * 24.0F + 10.0F);
    key("up");
    EXPECT_TRUE(isActive());
    move(3.0F, 0.5F);
    push({.type = EventType::PRESS, .source = Source::MOUSE_LEFT, .value = {1.0F, 0.0F}});
    move(2.0F, 1.5F);
    push({.type = EventType::RELEASE, .source = Source::MOUSE_LEFT});
    turn();
    EXPECT_EQ(selected(), " two th");
    ASSERT_EQ(field().selection().size(), 2U);
    EXPECT_EQ(field().selection()[1].size.x, 20.0F);
    key("enter", KeyModFlagBits::CTRL);
    EXPECT_FALSE(isActive());
}

TEST_F(FieldTest, WhatAnInputMethodHasNotWrittenYet) {
    open("if #text <= 9 then live.text = text end");
    test_->click("x");
    test_->type("ab");
    key("left");
    push({.type = EventType::COMPOSITION, .value = {1.0F, 1.0F}, .text = "にほ"});
    turn();
    EXPECT_EQ(text(), "ab");
    EXPECT_EQ(field().text().places().size(), 4U) << "it is shown between the others";
    EXPECT_EQ(caret(), 20.0F);
    ASSERT_EQ(field().composition().size(), 1U);
    EXPECT_EQ(field().composition()[0].size.x, 20.0F);
    push({.type = EventType::TEXT, .text = "日本"});
    turn();
    EXPECT_EQ(text(), "a日本b");
    push({.type = EventType::COMPOSITION, .value = {-1.0F, 0.0F}, .text = "に"});
    push({.type = EventType::TEXT, .text = "日"});
    turn();
    EXPECT_EQ(text(), "a日本b") << "too long for the handler";
    EXPECT_TRUE(field().composition().empty());
    set("");
    push({.type = EventType::COMPOSITION, .value = {-1.0F, 0.0F}, .text = "に"});
    turn();
    test_->click("below");
    EXPECT_EQ(text(), "に") << "nothing that is seen gets lost";
}

TEST_F(FieldTest, TheCaretBlinks) {
    open();
    test_->click("x");
    test_->type("a");
    EXPECT_TRUE(field().caret().has_value());
    test_->wait(0.55F);
    EXPECT_FALSE(field().caret().has_value());
    test_->wait(0.5F);
    EXPECT_TRUE(field().caret().has_value());
    test_->wait(0.5F);
    EXPECT_FALSE(field().caret().has_value());
    test_->type("b");
    EXPECT_TRUE(field().caret().has_value()) << "who types sees it";
}

TEST_F(FieldTest, HandlersMayDestroyIt) {
    for (const auto* code : {"live.on = false", "ui.close()", "error('x')", "ui.close() ui.open('test/field')", "live.on = false live.on = true"}) {
        SCOPED_TRACE(code);
        open(code);
        test_->click("x");
        test_->type("abc");
        key("enter");
        turn();
    }
    open("ui.close()");
    test_->click("x");
    push({.type = EventType::COMPOSITION, .value = {-1.0F, 0.0F}, .text = "a"});
    turn();
    test_->press("pad:b");
    EXPECT_FALSE(isActive());
}

/// An input method writes a syllable and begins the next one at the same moment.
TEST_F(FieldTest, MoreComesInTheSameTurnAfterItIsGone) {
    for (const auto& next :
         {input::Event{.type = EventType::COMPOSITION, .value = {-1.0F, 0.0F}, .text = "c"}, input::Event{.type = EventType::PRESS, .source = Source::LEFT}}) {
        open("if #text == 2 then ui.close() else live.text = text end");
        test_->click("x");
        test_->type("a");
        push({.type = EventType::TEXT, .text = "b"});
        push(next);
        turn();
        EXPECT_FALSE(isActive());
    }
}

TEST_F(FieldTest, AClickThatEndsACompositionMayCloseIt) {
    open("if #text == 2 then ui.close() else live.text = text end");
    test_->click("x");
    test_->type("a");
    push({.type = EventType::COMPOSITION, .value = {-1.0F, 0.0F}, .text = "b"});
    turn();
    test_->click("x");
    EXPECT_FALSE(isActive());
}

TEST_F(FieldTest, TheGameMayCloseItWhileTheMouseSelects) {
    open();
    test_->click("x");
    move(1.0F);
    push({.type = EventType::PRESS, .source = Source::MOUSE_LEFT, .value = {1.0F, 0.0F}});
    turn();
    test_->screens_.clear();
    push({.type = EventType::CURSOR, .source = Source::MOUSE, .cursor = {900, 500}, .value = {5, 5}});
    turn();
    EXPECT_FALSE(isActive());
}

TEST_F(FieldTest, AcceptBeginsItAlsoWhenItWantsTheEnterKey) {
    open();
    run("live.actions = true");
    test_->press("ui.down");
    test_->press("ui.accept");
    EXPECT_TRUE(isActive());
    EXPECT_EQ(log(), "") << "nothing is written yet";
    test_->type("a");
    key("enter");
    EXPECT_FALSE(isActive());
    EXPECT_EQ(log(), "accept");
}

/// C++ keeps the value, and sets it in its next update.
TEST_F(FieldTest, TheGameTakesTheTextLater) {
    open("live.wish = text");
    eval("live.wish = ''");
    test_->click("x");
    for (const auto* const letter : {"a", "b", "c"}) {
        test_->type(letter);
        run("live.text = live.wish");
    }
    EXPECT_EQ(text(), "abc");
    EXPECT_EQ(caret(), 30.0F);
    key("left");
    set("abd");
    EXPECT_EQ(caret(), 20.0F) << "that is another text";

    set("");
    for (const auto* const letter : {"a", "b", "c"}) {
        test_->type(letter);
        run("live.text = live.wish:upper()");
    }
    EXPECT_EQ(text(), "ABC");
}

TEST_F(FieldTest, NobodyWritesInSomethingDisabled) {
    open("live.text = text", "width = 200, disabled = live.locked");
    run("live.locked = false");
    test_->click("x");
    test_->type("a");
    run("live.locked = true");
    EXPECT_FALSE(isActive());
    test_->type("b");
    EXPECT_EQ(text(), "a");
}

TEST_F(FieldTest, KeysKnowTheLinesThatTheyShow) {
    open("live.text = text", "width = 130, max_lines = 4");
    test_->click("x");
    test_->type("one two three four");  // "one two ", "three four"
    ASSERT_EQ(field().text().lines().size(), 2U);
    EXPECT_EQ(caretPlace(), (vec2f{105, 29}));
    key("left");
    key("left");
    key("up");
    EXPECT_EQ(caretPlace().y, 5.0F);
    EXPECT_EQ(caret(), 70.0F) << "the end of a shorter line";
    key("home");
    EXPECT_EQ(caretPlace(), (vec2f{5, 5}));
    key("down");
    EXPECT_EQ(caretPlace(), (vec2f{5, 29}));
    key("end", KeyModFlagBits::SHIFT);
    EXPECT_EQ(selected(), "three four");
    key("home");
    EXPECT_EQ(caretPlace(), (vec2f{5, 29})) << "and not the beginning of the text";
    key("up");
    key("up");
    EXPECT_EQ(caretPlace(), (vec2f{5, 5}));
    key("down");
    key("down");
    EXPECT_EQ(caretPlace(), (vec2f{105, 29})) << "behind the last line is the end";
}

TEST_F(FieldTest, UpAndDownKeepTheColumn) {
    open("live.text = text", "width = 130, max_lines = 5");
    test_->click("x");
    set("abcdef\\n\\nabcdef");
    key("home", KeyModFlagBits::CTRL);
    for (int i = 0; i < 4; ++i) {
        key("right");
    }
    key("down");
    EXPECT_EQ(caretPlace(), (vec2f{5, 29}));
    key("down");
    EXPECT_EQ(caretPlace(), (vec2f{45, 53}));
    key("left");
    key("up");
    key("up");
    EXPECT_EQ(caretPlace(), (vec2f{35, 5})) << "another key begins a new column";
}

TEST_F(FieldTest, EndGoesBehindASpaceThatHasNoRoom) {
    open("live.text = text", "width = 112, max_lines = 3");
    test_->click("x");
    test_->type("abcdefghij ");
    key("end");
    test_->type("x");
    EXPECT_EQ(text(), "abcdefghij x");
}

/// An accent of its own belongs to the letter before it.
TEST_F(FieldTest, EndStaysInALineThatEndsWithAnAccent) {
    open("live.text = text", "width = 112, max_lines = 3");
    test_->click("x");
    test_->type("abcdefghijklmnop");
    ASSERT_EQ(field().text().lines().size(), 2U);
    const usize letters = field().text().lines()[1].begin;
    set("");
    test_->type(std::string(letters - 2, 'a') + "e\u0301" + "bcd");
    ASSERT_EQ(field().text().lines().size(), 2U);
    ASSERT_EQ(field().text().lines()[1].begin, letters);
    key("home", KeyModFlagBits::CTRL);
    key("end");
    EXPECT_EQ(caretPlace().y, 5.0F);
    key("end");
    EXPECT_EQ(caretPlace().y, 5.0F);
}

TEST_F(FieldTest, TheKeypadWithoutNumLockKnowsTheLinesToo) {
    open("live.text = text", "width = 130, max_lines = 4");
    test_->click("x");
    test_->type("one two three four");
    key("kp_7");
    EXPECT_EQ(caretPlace(), (vec2f{5, 29}));
    key("kp_8");
    EXPECT_EQ(caretPlace(), (vec2f{5, 5}));
}

/// Nothing of the caret stays behind.
TEST_F(FieldTest, ItIsPaintedAgainWhenItIsDisabled) {
    open("live.text = text", "width = 200, disabled = live.locked");
    run("live.locked = false");
    test_->click("x");
    ASSERT_TRUE(isActive());
    const auto version = [] {
        for (const auto* const part : UI::i().stage_.parts()) {
            if (part->find(TestUI::find("x")) != nullptr) {
                return part->version;
            }
        }
        return 0U;
    };
    eval("live.locked = true");
    turn();
    const u32 before = version();
    ASSERT_FALSE(isActive());
    turn();
    EXPECT_NE(version(), before);
}

TEST_F(FieldTest, AcceptGoesPastADisabledOne) {
    open("live.text = text", "width = 200, disabled = true", "modal = true, width = 600, height = 400, on_action = { [\"ui.accept\"] = log(\"page\") }");
    UI::i().pointing_->useKeys(true);
    UI::i().pointing_->point(UI::i().tree_.idOf(TestUI::find("x")));
    ASSERT_EQ(test_->pointed(), "x");
    test_->press("ui.accept");
    EXPECT_EQ(log(), "page");
}

TEST_F(FieldTest, ADoubleClickKeepsItsWordWhenTheHandShakes) {
    open();
    set("hello big world");
    move(7.0F);
    push({.type = EventType::PRESS, .source = Source::MOUSE_LEFT, .value = {2.0F, 0.0F}});
    turn();
    move(7.2F);
    EXPECT_EQ(selected(), "big");
    move(12.0F);
    EXPECT_EQ(selected(), "big wo") << "but it can be pulled";
}

TEST_F(FieldTest, LettersOfAnotherSize) {
    open("live.text = text", "width = 400, height = 90, font_size = live.size, align = live.align");
    run("live.size = 20 live.align = 'left'");
    test_->click("x");
    test_->type("abc");
    EXPECT_EQ(caret(), 30.0F);
    run("live.size = 40");
    EXPECT_EQ(field().text().lines().size(), 1U);
    EXPECT_EQ(caret(), 60.0F);
    run("live.align = 'right'");
    EXPECT_EQ(caret(), 388.0F) << "at the right edge, and inside of the field";
}

/// It belongs to what the player has done, so no press has to wait.
TEST_F(FieldTest, APageThatItOpens) {
    write("test/next.lua", "return ui.component(function() return { modal = true, width = 9, height = 9 } end)");
    open("live.text = text if text == 'ab' then ui.open('test/next') end");
    test_->click("x");
    push({.type = EventType::TEXT, .text = "a"});
    push({.type = EventType::TEXT, .text = "b"});
    turn();
    EXPECT_EQ(UI::i().stage_.parts().size(), 2U);
    EXPECT_FALSE(UI::i().pointing_->isGuarding());
}

// The field shows the table: for a handler that takes everything, nothing, or 20 letters.
TEST_F(FieldTest, RandomKeys) {
    std::mt19937 random{1};  // NOLINT(bugprone-random-generator-seed) A mistake has to come again.
    for (const auto* take : {"live.text = text", "", "if utf8_length(text) <= 20 then live.text = text end"}) {
        SCOPED_TRACE(take);
        open(std::string{"local function utf8_length(t) return select(2, t:gsub('[^\\128-\\191]', '')) end "} + take);
        test_->click("x");
        const auto one = [&](auto&&... list) { return std::array{list...}[random() % sizeof...(list)]; };
        for (int i = 0; i < 500; ++i) {
            const auto mods =
                one(input::KeyModFlags{}, input::KeyModFlags{}, input::KeyModFlags{KeyModFlagBits::SHIFT}, input::KeyModFlags{KeyModFlagBits::CTRL});
            switch (random() % 4) {
                case 0:
                case 1:
                    push({.type = EventType::TEXT, .text = one("a", "b ", "<", "é", "日", "\U0001F600", "x-y", "\n")});
                    break;
                case 2:
                    key(one("left", "right", "home", "end", "backspace", "delete"), mods);
                    break;
                default:
                    key(one("a", "z", "y", "left"), KeyModFlagBits::CTRL, one(U'a', U'z', U'y'));
            }
            turn();
            ASSERT_TRUE(isActive());
            const auto shown = test_->text("x");
            ASSERT_EQ(shown, field().edit_.text()) << "after " << i;
            ASSERT_EQ(shown, text());
            ASSERT_EQ(field().text().places().size(), toUtf32(shown).size());
            const f32 x = field().caretBox().pos.x;
            ASSERT_TRUE(x >= 5.0F && x + 2.0F <= 195.01F) << x << " is outside, after " << i;
            ASSERT_LE(std::string_view{take}.empty() ? toUtf32(shown).size() : 0, 0U);
        }
        EXPECT_EQ(messages(), "");
    }
}
