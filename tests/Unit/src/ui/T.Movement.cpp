#include <gtest/gtest.h>
#include <spdlog/fmt/fmt.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include "UITest.h"
#include "mle/ui/Stage.h"
#include "mle/ui/Tree.h"
#include "mle/ui/UI.h"
#include "mle/utils/Types.h"

namespace {
class MovementTest : public UITest {
  protected:
    /// A page with these elements, not modal
    void page(const std::string& elements, const std::string& before = "") {
        screen(fmt::format("return ui.component(function() {} return {{ name = \"page\", width = 1000, height = 600, {} }} end)", before, elements));
    }

    static std::string hex(u32 color) {
        return fmt::format("{:02X}{:02X}{:02X}{:02X}", color & 0xFFU, color >> 8U & 0xFFU, color >> 16U & 0xFFU, color >> 24U);
    }
    static f32 opacity(std::string_view name) { return look(name).opacity; }
};
}  // namespace

TEST_F(MovementTest, AStateChangesTheLookAtOnceWithoutATransition) {
    page(
        "{ name = \"x\", width = 50, height = 50, color = \"#102030\", background = \"black\", hover = { background = \"white\", x = 8 }, pressed = { y = 2 },"
        " on_click = function() end, { name = \"text\", text = \"a\" } }");
    EXPECT_EQ(hex(look("x").background[0]), "000000FF");
    test_->point("x");
    EXPECT_EQ(hex(look("x").background[0]), "FFFFFFFF");
    EXPECT_EQ(test_->rect("x").pos(), (vec2f{8, 0}));
    EXPECT_EQ(look("x").shift, (vec2f{8, 0}));
    press("mouse_left");
    turn();
    turn();
    EXPECT_EQ(look("x").shift, (vec2f{8, 2})) << "pressed lies over hover";
    release("mouse_left");
    turn();
    turn();
    EXPECT_EQ(look("x").shift, (vec2f{8, 0}));
}

TEST_F(MovementTest, HoverIsForEverythingAroundAndForPartsThatAreNoControls) {
    page(R"({ name = "row", dir = "row", hover = { border = 1 }, on_click = function() end,
	{ name = "icon", width = 50, height = 50, hover = { border = 1 } },
	{ name = "inner", width = 50, height = 50, hover = { border = 1 }, on_click = function() end, { name = "part", width = 9, height = 9, hover = { border = 1 } } },
	{ name = "other", width = 50, height = 50, hover = { border = 1 }, on_click = function() end, { name = "its", width = 9, height = 9, hover = { border = 1 } } } })");
    const auto lit = [&] {
        std::string all;
        for (const auto* name : {"row", "icon", "inner", "part", "other", "its"}) {
            all += look(name).border > 0.0F ? fmt::format("{} ", name) : "";
        }
        return all;
    };
    EXPECT_EQ(lit(), "");
    test_->point("icon");
    EXPECT_EQ(lit(), "row icon ");
    test_->point("inner");
    EXPECT_EQ(lit(), "row icon inner part ");
}

TEST_F(MovementTest, ATransitionGoesFromWhatIsSeenFastAtFirst) {
    start();
    eval("live.on = false");
    page("{ name = \"x\", width = 50, height = 50, transition = 1, opacity = live.on and 0 or 1, background = live.on and \"#FFFFFF\" or \"#000000\" }");
    EXPECT_EQ(opacity("x"), 1.0F);
    eval("live.on = true");
    turn(0.25F);
    EXPECT_NEAR(opacity("x"), 1.0F - 0.25F * 1.75F, 1e-5F) << "t * (2 - t)";
    EXPECT_EQ(look("x").background[0] & 0xFFU, as<u32>(std::lround(255.0F * 0.25F * 1.75F))) << "colors are mixed as their numbers";
    const f32 seen = opacity("x");
    eval("live.on = false");
    turn(0.5F);
    EXPECT_NEAR(opacity("x"), std::lerp(seen, 1.0F, 0.75F), 1e-5F) << "it turns round where it is";
    turn(0.6F);
    EXPECT_EQ(opacity("x"), 1.0F);
}

TEST_F(MovementTest, AColorOfTheParentMovesTheChildOnlyOnce) {
    start();
    eval("live.on = false");
    page("{ name = \"x\", transition = 1, color = live.on and \"#FFFFFF\" or \"#000000\", { name = \"text\", text = \"a\", transition = 1 } }");
    eval("live.on = true");
    turn(0.5F);
    EXPECT_EQ(look("text").color, look("x").color);
    EXPECT_EQ(look("x").color & 0xFFU, 191U);
}

TEST_F(MovementTest, GlideMovesTheWholeElementToItsNewPlace) {
    start();
    eval("live.items = { 1, 2 }");
    page("ui.each(live.items, function(i) return { width = 100, height = 40, glide = 1, { name = \"in \" .. i, width = 10, height = 10 } } end)");
    EXPECT_EQ(test_->rect("in 2").top(), 40.0F);
    eval("live.items = { 2 }");
    turn(0.5F);
    EXPECT_NEAR(test_->rect("in 2").top(), 10.0F, 1e-3F);
    turn(0.6F);
    EXPECT_EQ(test_->rect("in 2").top(), 0.0F);
    eval("live.items = { 3, 2 }");
    turn(0.0F);
    EXPECT_EQ(test_->rect("in 3").top(), 0.0F) << "what is new is at its place";
}

TEST_F(MovementTest, WhatIsNewComesInAndWhatIsGoneGoes) {
    start();
    eval("live.items = { 1, 2, 3 }");
    page(
        "ui.each(live.items, function(i) return { width = 100, height = 40, enter = { opacity = 0, x = 80, time = 1 }, exit = { opacity = 0, time = 0.5 }, "
        "on_click = "
        "function() end, { name = \"in \" .. i, width = 10, height = 10 } } end)");
    eval("live.items = { 1, 3, 4 }");
    turn(0.25F);
    EXPECT_NEAR(opacity("in 4"), 0.25F * 1.75F, 1e-5F);
    EXPECT_NEAR(test_->rect("in 4").left(), 80.0F * (1.0F - 0.25F * 1.75F), 1e-3F);
    EXPECT_EQ(test_->rect("in 3").top(), 40.0F) << "the one that leaves has no room any more";
    EXPECT_FALSE(has("in 2"));

    const auto& items = UI::i().stage_.parts().front()->items;
    const auto leaving = std::ranges::find(items, false, &ui::Stage::Item::has_input);
    ASSERT_NE(leaving, items.end());
    EXPECT_EQ(leaving->box.pos, (vec2f{0, 40})) << "it stays where it was";
    EXPECT_NEAR(leaving->look.opacity, 1.0F - 0.5F * 1.5F, 1e-5F);
    EXPECT_EQ(items.end() - leaving, 2) << "above its siblings, with everything in it";
    EXPECT_EQ(UI::i().tree_.count(), 9U);
    turn(0.3F);
    turn();
    EXPECT_EQ(UI::i().tree_.count(), 7U) << "and then it is gone";
}

TEST_F(MovementTest, WhatComesBackIsANewOne) {
    start();
    eval("live.on = true");
    page("live.on and { name = \"x\", width = 50, height = 50, exit = { opacity = 0, time = 1 } }");
    const u32 birth = UI::i().tree_[TestUI::find("x")].birth;
    eval("live.on = false");
    turn(0.1F);
    eval("live.on = true");
    turn(0.1F);
    EXPECT_NE(UI::i().tree_[TestUI::find("x")].birth, birth);
    EXPECT_EQ(opacity("x"), 1.0F);
    EXPECT_EQ(UI::i().tree_.count(), 3U) << "both are there";
    test_->wait(1.0F);
    EXPECT_EQ(UI::i().tree_.count(), 2U);
}

TEST_F(MovementTest, WhatIsInSomethingThatGoesGoesWithIt) {
    start();
    eval("live.on = true");
    page("live.on and { exit = { opacity = 0, time = 0.5 }, { name = \"x\", width = 50, height = 50, exit = { opacity = 0, time = 9 } } }");
    eval("live.on = false");
    test_->wait(0.6F);
    EXPECT_EQ(UI::i().tree_.count(), 1U);

    page("live.on and { { width = 50, height = 50, exit = { opacity = 0, time = 9 } } }");
    eval("live.on = true");
    turn();
    EXPECT_EQ(UI::i().tree_.count(), 3U);
    eval("live.on = false");
    turn();
    EXPECT_EQ(UI::i().tree_.count(), 1U) << "nothing holds what has no exit itself";
}

TEST_F(MovementTest, AScreenThatClosesGoesToo) {
    write("test/a.lua", "return ui.component(function() return { modal = \"black\", width = 50, height = 50, exit = { opacity = 0, time = 0.5 } } end)");
    start();
    auto a = UI::i().open("test/a");
    turn();
    turn();
    a.close();
    turn(0.25F);
    ASSERT_EQ(UI::i().stage_.parts().size(), 1U);
    const auto& part = *UI::i().stage_.parts().back();
    EXPECT_TRUE(part.is_leaving);
    EXPECT_EQ(part.items[0].kind, ui::Stage::Item::Kind::COVER);
    EXPECT_NEAR(part.items[0].look.opacity, 0.25F, 1e-5F) << "what covers the rest goes with it";
    EXPECT_EQ(UI::i().stage_.modal(), nullptr);
    test_->wait(0.4F);
    EXPECT_EQ(UI::i().tree_.count(), 0U);
}

TEST_F(MovementTest, AFlashIsForAnotherValueAndNotForANewElement) {
    start();
    eval("live.hits = 3 live.other = 1");
    page("{ name = \"x\", width = live.other, height = 50, background = \"#000000\", flash = { on = live.hits, background = \"#FFFFFF\", time = 1 } }");
    const auto red = [&] { return look("x").background[0] & 0xFFU; };
    EXPECT_EQ(red(), 0U);
    eval("live.hits = 4");
    turn(0.0F);
    EXPECT_EQ(red(), 255U);
    turn(0.5F);
    EXPECT_EQ(red(), 64U);
    eval("live.other = 2");
    turn(0.5F);
    EXPECT_EQ(red(), 0U);
    turn(0.5F);
    EXPECT_EQ(red(), 0U);
}

TEST_F(MovementTest, ALoopSwaysForEver) {
    page("{ name = \"x\", text = \">\", loop = { opacity = 0, time = 1 } }");
    turn(0.0F);
    const f32 begin = opacity("x");
    turn(2.0F);
    EXPECT_NEAR(opacity("x"), begin, 1e-4F) << "there and back";
    EXPECT_TRUE(UI::i().moving());
    f32 least = 1.0F;
    f32 most = 0.0F;
    for (int i = 0; i < 40; ++i) {
        turn(0.05F);
        least = std::min(least, opacity("x"));
        most = std::max(most, opacity("x"));
    }
    EXPECT_NEAR(least, 0.0F, 0.01F);
    EXPECT_NEAR(most, 1.0F, 0.01F);
}

TEST_F(MovementTest, LettersComeOneAfterTheOther) {
    start();
    eval("live.text = 'a<icons/x.png><b>bc</>' live.typed = 10 live.done = 0");
    write("icons/x.png", png(8, 8));
    page("{ name = \"x\", text = live.text, typed = live.typed, on_typed = function() live.done = live.done + 1 end }");
    eval("live.text = '<key:ui.back><b>abc</> d' live.done = 0");
    const f32 width = [&] {
        turn(0.1F);
        return test_->rect("x").width();
    }();
    EXPECT_GT(width, 0.0F);
    const auto letters = item("x").letters;
    turn(0.1F);
    EXPECT_EQ(item("x").letters, letters + 1);
    EXPECT_EQ(test_->rect("x").width(), width) << "it has the size of the whole text from the start";
    EXPECT_EQ(eval("live.done"), "0");
    test_->wait(3.0F);
    EXPECT_EQ(eval("live.done"), "1");
    EXPECT_EQ(item("x").letters, UI::i().tree_[TestUI::find("x")].spec.letters.size());

    eval("live.text = 'something else'");
    turn(0.1F);
    EXPECT_EQ(item("x").letters, 1U) << "another text begins anew";
    eval("live.typed = false");
    turn(0.1F);
    EXPECT_EQ(item("x").letters, 14U) << "a click can show all of it";
    test_->wait(3.0F);
    EXPECT_EQ(eval("live.done"), "1") << "nobody has typed it to the end";
    eval("live.typed = 10");
    turn(0.1F);
    EXPECT_EQ(item("x").letters, 1U);
    EXPECT_EQ(messages(), "");
}

TEST_F(MovementTest, SomethingDisabledIsSeeThroughAndHasNoStates) {
    page(
        "{ disabled = true, name = \"x\", width = 50, height = 50, hover = { border = 1 }, on_click = function() end, { name = \"in\", width = 5, height = 5 } "
        "}");
    test_->point("x");
    EXPECT_EQ(test_->pointed(), "x") << "so that its tooltip can say why";
    EXPECT_EQ(look("x").border, 0.0F);
    EXPECT_NEAR(opacity("in"), 0.4F, 1e-5F);
    write("mle/ui/theme.patch.lua", "require(\"mle/ui/theme\").disabled = 0.5");
    reload();
    EXPECT_NEAR(opacity("in"), 0.5F, 1e-5F);
}

// The places and looks after the same time have to be the same ones, however often somebody has asked for them.
TEST_F(MovementTest, SixtyAndTwoHundredFortyUpdatesInASecond) {
    write("test/all.lua", R"(return ui.component(function()
	local n = live.n
	return {
		modal = "black", width = 500, height = 300, enter = { opacity = 0, y = 50, time = 0.3 },
		{ name = "a", width = 50, height = 50, transition = 0.2, x = n * 30, background = n % 2 == 0 and "red500" or "blue500", flash = { on = n, scale = 2, time = 0.5 } },
		{ name = "b", width = 50 + n * 10, height = 30 * n, glide = 0.35 },
		{ name = "c", width = 50, height = 50, glide = 0.35, loop = { opacity = 0.2, time = 0.7 }, on_click = function() end },
		{ name = "d", text = "some letters that come one after the other " .. n, typed = 20 },
		{ name = "e", height = 50, width = 100, scroll = "y", first = true, ui.each({ 1, 2, 3, 4, 5, 6, 7, 8, 9 }, function(i) return { name = i, width = 90, height = 40, on_click = function() end } end) },
		n % 2 == 0 and { name = "f", width = 30, height = 30, exit = { opacity = 0, x = 9, time = 0.39 }, enter = { scale = 0, time = 0.19 } },
	}
end)
)");
    const auto play = [&](int factor) {
        start();
        eval("live.n = 0");
        std::ignore = UI::i().check_.set(false);
        const auto hnd = UI::i().open("test/all");
        std::vector<f32> seen;
        for (int i = 0; i < 120; ++i) {
            if (i % 25 == 24) {
                eval("live.n = live.n + 1");
            }
            if (i == 40 || i == 60) {
                push({.type = input::EventType::AXIS, .source = input::Source::PAD_RSTICK, .value = {0.0F, i == 40 ? -1.0F : 0.0F}});
            }
            if (i == 75) {
                push({.type = input::EventType::CURSOR, .source = input::Source::MOUSE, .cursor = {960, 640}, .value = {100, 100}});
                push({.type = input::EventType::AXIS, .source = input::Source::WHEEL, .value = {-1.0F, 0.0F}});
            }
            for (int k = 0; k < factor; ++k) {
                turn(1.0F / 60.0F / as<f32>(factor));
            }
            for (const auto* name : {"a", "b", "c", "d", "e", "5", "f"}) {
                const auto each = has(name) ? item(name) : ui::Stage::Item{};
                seen.insert(seen.end(), {each.box.pos.x, each.box.pos.y, each.box.size.x, each.look.opacity, as<f32>(each.look.background[0] & 0xFFU),
                                         as<f32>(each.letters)});
            }
        }
        return seen;
    };
    const auto slow = play(1);
    const auto fast = play(4);
    ASSERT_EQ(slow.size(), fast.size());
    for (usize i = 0; i < slow.size(); ++i) {
        ASSERT_NEAR(slow[i], fast[i], i % 6 >= 4 ? 1.01F : 0.02F) << "number " << i;  // One letter or one step of a color, because they are whole numbers
    }
}

TEST_F(MovementTest, NothingMovesInAnUpdateWithoutAChange) {
    page("{ name = \"x\", width = 50, height = 50, transition = 0.1, hover = { border = 1 }, on_click = function() end }");
    test_->wait(1.0F);
    const u32 version = UI::i().stage_.parts().front()->version;
    test_->wait(1.0F);
    EXPECT_FALSE(UI::i().moving());
    EXPECT_EQ(UI::i().stage_.parts().front()->version, version) << "nobody has to draw it again";
    test_->point("x");
    EXPECT_NE(UI::i().stage_.parts().front()->version, version);
}

/// `flash = hits and { on = hits, ... }`: before the first hit there is none.
TEST_F(MovementTest, TheFirstFlashIsSeen) {
    start();
    eval("live.hits = false live.on = true");
    page("live.on and { name = \"x\", width = 50, height = 50, opacity = 1, flash = live.hits and { on = live.hits, opacity = 0, time = 1 } }");
    EXPECT_EQ(opacity("x"), 1.0F);
    eval("live.hits = 1");
    turn(0.0F);
    EXPECT_EQ(opacity("x"), 0.0F);
    run("live.on = false");
    eval("live.on = true");
    turn(0.0F);
    EXPECT_EQ(opacity("x"), 1.0F) << "a new element does not flash";
}

TEST_F(MovementTest, WhatGoesAlreadyDoesNotComeBack) {
    write("test/list.lua", R"(return ui.component(function() return { width = 500, height = 300, exit = { opacity = 0, time = 1 },
	live.on and { width = 50, height = 50, exit = { opacity = 0, time = 1 } } } end))");
    start();
    eval("live.on = true");
    auto list = UI::i().open("test/list");
    turn();
    turn();
    eval("live.on = false");
    turn(0.5F);
    const auto row = [] {
        const auto parts = UI::i().stage_.parts();
        return parts.empty() || parts[0]->items.size() < 2 ? -1.0F : parts[0]->items[1].look.opacity;
    };
    const f32 before = row();
    EXPECT_NEAR(before, 0.25F, 1e-3F);
    list = {};
    turn(0.1F);
    EXPECT_LT(row(), before);
}
