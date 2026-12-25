#include <gtest/gtest.h>
#include <spdlog/fmt/fmt.h>

#include <memory>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "UITest.h"
#include "mle/core/Console.h"
#include "mle/core/Result.h"
#include "mle/ui/Tree.h"
#include "mle/ui/UI.h"
#include "mle/utils/Types.h"

namespace {
class ScreensTest : public UITest {
  protected:
    void SetUp() override {
        for (const auto& [name, align] : {std::pair{"a", "left"}, {"b", "center"}, {"c", "right"}}) {
            write(
                fmt::format("ui/{}.lua", name),
                fmt::format("return ui.component({{ text = \"{}\" }}, function(o)\n"
                            "\tlocal self = ui.state{{ count = 0 }}\n"
                            "\treturn {{ name = \"in {}\", at = \"{}\", text = o.text .. self.count, on_click = function() self.count = self.count + 1 end }}\n"
                            "end)\n",
                            name, name, align));
        }
        start();
    }

    /// The texts of all screens, from the lowest to the highest
    static std::string shown() {
        std::string all;
        const auto& tree = UI::i().tree_;
        for (u32 n = tree[ui::Tree::ROOT].first; n != ui::NONE; n = tree[n].next) {
            all += (all.empty() ? "" : " ") + tree[n].spec.text;
        }
        return all;
    }
};
}  // namespace

TEST_F(ScreensTest, AScreenIsOpenAsLongAsItsHandle) {
    {
        const auto a = UI::i().open("ui/a");
        EXPECT_EQ(shown(), "a0");
        {
            const auto b = UI::i().open("ui/b");
            EXPECT_EQ(shown(), "a0 b0");
        }
        EXPECT_EQ(shown(), "a0");
    }
    EXPECT_EQ(shown(), "");
    EXPECT_EQ(UI::i().tree_.count(), 0U);
}

TEST_F(ScreensTest, ScreensLieOnEachOther) {
    write("test/one.lua", "return ui.component(function() return { name = \"one\", width = 100, height = 50 } end)");
    write("test/two.lua", "return ui.component(function() return { name = \"two\", width = 10, height = 10 } end)");
    start();
    test_->open("test/one");
    test_->open("test/two");
    EXPECT_EQ(places("one two"), "one 0 0 100 50, two 0 0 10 10");
}

TEST_F(ScreensTest, HandlesMove) {
    ui::ScreenHnd other;
    {
        auto a = UI::i().open("ui/a");
        ui::ScreenHnd next = std::move(a);
        other = std::move(next);
    }
    EXPECT_EQ(shown(), "a0");
    other = UI::i().open("ui/b");
    EXPECT_EQ(shown(), "b0");
    other = {};
    EXPECT_EQ(shown(), "");
}

TEST_F(ScreensTest, WhoOpensLastOwnsTheScreen) {
    auto first = UI::i().open("ui/a");
    const auto b = UI::i().open("ui/b");
    test_->click("in a");
    auto second = UI::i().open("ui/a");
    EXPECT_EQ(shown(), "b0 a1") << "it is the highest one now, and keeps its state";
    first.close();
    EXPECT_EQ(shown(), "b0 a1");
    second.close();
    EXPECT_EQ(shown(), "b0");
}

TEST_F(ScreensTest, ScriptsOpenAndCloseThemToo) {
    run("ui.open(\"ui/a\", { text = \"x\" })");
    run("ui.open(\"ui/b\")");
    EXPECT_EQ(shown(), "x0 b0");
    run("ui.open(\"ui/a\", { text = \"y\" })");
    EXPECT_EQ(shown(), "b0 y0");
    run("ui.close(\"ui/b\") ui.close(\"ui/nothing\")");
    EXPECT_EQ(shown(), "y0");
    EXPECT_EQ(messages(), "");
}

TEST_F(ScreensTest, AHandlerClosesItsOwnScreen) {
    screen("return ui.component(function() return { { { name = \"x\", width = 20, height = 20, on_click = function() ui.close() end } } } end)");
    const auto a = UI::i().open("ui/a");
    test_->click("x");
    EXPECT_EQ(shown(), "a0");
    EXPECT_EQ(messages(), "");
}

TEST_F(ScreensTest, AHandlerMayTakeAwayWhatItStandsOn) {
    eval("live.items = { { id = 1 }, { id = 2 } }");
    screen(R"(local row = ui.component({ item = ui.needed }, function(o)
	local self = ui.state{ count = 0 }
	return { name = "row" .. o.item.id, width = 20, height = 20, on_click = function()
		live.items = {}
		self.count = self.count + 1
		ui.close("test/page")
		ui.open("ui/b")
		self.count = self.count + 1
		error("and then this")
	end }
end)
return ui.component(function() return { ui.each(live.items, row) } end)
)");
    const u32 row = TestUI::find("row1");
    const u32 birth = UI::i().tree_[row].birth;
    test_->click("row1");
    EXPECT_EQ(shown(), "b0");
    EXPECT_EQ(takeMessages(), "test/page.lua:9: test/page > 1 > row1: on_click: and then this\n");
    EXPECT_FALSE(UI::i().core_->call<bool>("send", row, birth, "on_click").value()) << "it is gone, whoever has its number now";
}

TEST_F(ScreensTest, ANumberThatIsUsedAgainIsAnotherElement) {
    start();
    eval("live.what = \"first\"");
    screen("return ui.component(function() local what = live.what return { what and { name = what, on_click = function() live.clicked = what end } } end)");
    const auto& tree = UI::i().tree_;
    const u32 node = TestUI::find("first");
    const u32 birth = tree[node].birth;
    run("live.what = false");
    run("live.what = \"second\"");
    ASSERT_EQ(TestUI::find("second"), node);
    const auto click = [&](u32 born) { return UI::i().core_->call<bool>("send", node, born, "on_click").value_or(false); };
    EXPECT_FALSE(click(birth));
    EXPECT_EQ(eval("live.clicked"), "nil");
    EXPECT_TRUE(click(tree[node].birth));
    EXPECT_EQ(eval("live.clicked"), "\"second\"");
}

TEST_F(ScreensTest, FilesAreLoadedAgainInsideOfAHandler) {
    start();
    test_->function("change_files", [&] {
        write("test/page.lua", "return ui.component(function() return { { name = \"new\", text = \"new\" } } end)");
        reload();
    });
    screen(R"(return ui.component(function()
	local self = ui.state{ count = 0 }
	return { { { name = "x", text = self.count, on_click = function() G.change_files() self.count = self.count + 1 error("and then this") end } } }
end)
)");
    test_->click("x");
    EXPECT_EQ(test_->text("new"), "new");
    EXPECT_FALSE(test_->has("x"));
    EXPECT_EQ(takeMessages(), "test/page.lua:3: test/page > x: on_click: and then this\n");
}

TEST_F(ScreensTest, AUnitIsAPixelOfAScreenWith1920x1080) {
    screen("return ui.component(function() return { at = \"fill\", name = \"all\" } end)");
    const auto size_at = [&](vec2i window, f32 scale) {
        std::ignore = UI::i().scale_.set(scale);
        test_->resize(window);
        return places("all").substr(4);
    };
    EXPECT_EQ(size_at({1920, 1080}, 1.0F), "0 0 1920 1080");
    EXPECT_EQ(size_at({1280, 720}, 1.0F), "0 0 1920 1080");
    EXPECT_EQ(size_at({3840, 2160}, 1.0F), "0 0 1920 1080");
    EXPECT_EQ(size_at({2560, 1080}, 1.0F), "0 0 2560 1080");
    EXPECT_EQ(size_at({1080, 1920}, 1.0F), "0 0 1920 3413.33");
    EXPECT_EQ(size_at({1920, 1080}, 1.5F), "0 0 1280 720");
    EXPECT_EQ(size_at({0, 0}, 1.5F), "0 0 1280 720") << "a window that is minimized changes nothing";
}

TEST_F(ScreensTest, TheScaleBeginsWithWhatTheDesktopSuggests) {
    auto& scale = UI::i().scale_;
    const auto start_value = [&](vec2u window, f32 desktop_scale) {
        UI::i().resize(window, desktop_scale);
        return scale.get();
    };
    EXPECT_EQ(start_value({1920, 1080}, 1.0F), 1.0F);
    EXPECT_EQ(start_value({1920, 1080}, 1.5F), 1.5F) << "a laptop";
    EXPECT_EQ(start_value({3840, 2160}, 1.5F), 1.0F) << "a large monitor";
    EXPECT_EQ(start_value({3840, 2160}, 5.0F), 1.5F);
    EXPECT_EQ(scale.set(0.8F), Result::OK);
    EXPECT_EQ(start_value({1920, 1080}, 1.5F), 0.8F) << "the player has decided";
    EXPECT_NE(scale.set(2.0F), Result::OK);
    EXPECT_EQ(scale.get(), 0.8F);
}

TEST_F(ScreensTest, ACVarThatWasChangedRightNowIsNoMistake) {
    std::ignore = UI::i().check_.set(true);
    write("test/scale.lua", "return ui.component(function() return { name = \"scale\", text = cvars[\"ui.scale\"] } end)");
    reload();
    test_->open("test/scale");
    std::ignore = UI::i().scale_.set(1.2F);
    UI::i().update(1.1F);  // The console has not told anybody yet.
    EXPECT_EQ(takeMessages(), "");
    EXPECT_EQ(test_->text("scale"), "1.2");
}

TEST_F(ScreensTest, TheEngineTellsWhenAScreenIsNotRightAnyMore) {
    std::ignore = UI::i().check_.set(true);
    write("test/stale.lua", R"(local other = require("test/other")
return ui.component(function() return { name = "page", { name = "gold", text = other.gold, tint = other.tint }, { name = "right", text = "5" } } end)
)");
    write("test/other.lua", "return { gold = 5 }");
    reload();
    test_->open("test/stale");
    test_->wait(1.1F);
    EXPECT_EQ(takeMessages(), "");
    eval("require(\"test/other\").gold = 6");
    test_->wait(0.5F);
    EXPECT_EQ(takeMessages(), "") << "once per second";
    test_->wait(0.6F);
    EXPECT_EQ(takeMessages(), "test/stale.lua:2: test/stale > page > gold: was 5 and is 6, but nobody told the UI. What a screen shows belongs into live\n");
    EXPECT_EQ(test_->text("gold"), "6") << "now it is right";
    eval("require(\"test/other\").tint = \"red500\"");
    test_->wait(1.1F);
    EXPECT_EQ(takeMessages(),
              "test/stale.lua:2: test/stale > page > gold: was nil and is \"red500\", but nobody told the UI. What a screen shows belongs into live\n");
    eval("require(\"test/other\").tint = nil");
    test_->wait(1.1F);
    EXPECT_EQ(
        takeMessages(),
        "test/stale.lua:2: test/stale > page > gold: \"tint\" was \"red500\" and is gone, but nobody told the UI. What a screen shows belongs into live\n");
    std::ignore = UI::i().check_.set(false);
    eval("require(\"test/other\").gold = 7");
    test_->wait(1.1F);
    EXPECT_EQ(takeMessages(), "");
}

TEST_F(ScreensTest, TheSameTableWithOtherValuesIsToldToo) {
    std::ignore = UI::i().check_.set(true);
    screen(R"(local element = { name = "x", text = "a" }
return ui.component(function() return { name = "page", element, { name = "change", width = 20, height = 20, on_click = function() element.text = "b" end } } end)
)");
    test_->click("change");
    test_->wait(1.1F);
    EXPECT_EQ(takeMessages(),
              "test/page.lua:2: test/page > page > x: a table in it was changed, but it is still the same table. Make a new one whenever something "
              "in it is different\n");
    EXPECT_EQ(test_->text("x"), "b");
}

TEST_F(ScreensTest, WhatDoesNotFit) {
    screen(R"(return ui.component(function() return { name = "page", width = 1000, height = 600, font = "test",
	{ name = "none", width = 0, height = 20, background = "red500" },
	{ name = "empty", width = "0%", height = 20, background = "red500", filled = 0 },
	{ name = "wide", width = 1200, height = 20 },
	{ name = "cut", width = 50, height = 24, max_lines = 1, text = "a long text that is cut" },
	{ name = "high", width = 100, height = 10, text = "abc" },
	{ name = "out", at = { 1900, 20 }, text = "out of the screen" },
	{ name = "area", scroll = "y", height = 50, { name = "in it", width = 100, height = 500, text = "text" } },
} end)
)");
    EXPECT_EQ(fmt::format("{}\n", fmt::join(test_->misfits(), "\n")), R"(test/page > page > none has the size 0, nothing of it is seen
test/page > page > wide is larger than the room in its parent
test/page > page > cut "a long text that is cut" is cut
test/page > page > high "abc" is higher than its box
test/page > page > out "out of the screen" sticks out of the screen
)");
    EXPECT_EQ(messages(), "");
}

TEST_F(ScreensTest, AWrongScreenComesAsSoonAsItIsRight) {
    write("ui/late.lua", "return ui.component(function() return { name = \"late\", text = \"here\" end)");
    reload();
    const auto late = UI::i().open("ui/late");
    const auto a = UI::i().open("ui/a");
    EXPECT_EQ(shown(), "a0");
    EXPECT_TRUE(takeMessages().starts_with("ui/late.lua:1: "));
    write("ui/late.lua", "return ui.component(function() return { name = \"late\", text = \"here\" } end)");
    reload();
    EXPECT_EQ(shown(), "here a0") << "at its place";
    EXPECT_EQ(messages(), "");
}

TEST_F(ScreensTest, AMistakeLeavesTheLastGoodScreen) {
    eval("live.gold = 1");
    screen("return ui.component(function() return { name = \"x\", text = live.gold + 0 } end)");
    run("live.gold = \"many\"");
    EXPECT_EQ(test_->text("x"), "1");
    EXPECT_EQ(takeMessages(), "test/page.lua:1: test/page: attempt to perform arithmetic on field 'gold' (a string value)\n");
    run("live.gold = 2");
    EXPECT_EQ(test_->text("x"), "2");
}

TEST_F(ScreensTest, ACommandListsAllValues) {
    UI::i().set("gold", 5);
    eval("live.page = { \"map\" }");
    const Log log;
    EXPECT_EQ(Console::i().run("ui.live"), Result::OK);
    EXPECT_EQ(log.text(), "live.drag = false (C++)\nlive.gold = 5 (C++)\nlive.page = { \"map\" } (a script)\nlive.window_trial = false (C++)\n");
}

TEST_F(ScreensTest, ItRunsAgainAfterAShutdown) {
    screen("return ui.component(function() return { name = \"x\", text = live.gold } end)");
    screens_.push_back(UI::i().open("ui/a"));
    test_.reset();
    EXPECT_FALSE(UI::running());
    screens_.clear();  // Late, but that is no crash.
    test_ = std::make_unique<TestUI>();
    UI::i().set("gold", 7);
    test_->open("test/page");
    EXPECT_EQ(test_->text("x"), "7");
    EXPECT_EQ(UI::i().tree_.count(), 1U);
}
