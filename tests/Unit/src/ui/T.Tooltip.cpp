#include <gtest/gtest.h>
#include <spdlog/fmt/fmt.h>

#include <string>
#include <string_view>
#include <tuple>
#include <vector>

#include "UITest.h"
#include "mle/ui/Stage.h"
#include "mle/ui/UI.h"
#include "mle/utils/Types.h"

namespace {
class TooltipTest : public UITest {
  protected:
    void page(const std::string& elements, const std::string& keys = "width = 1000, height = 600") {
        if (!test_) {
            start();
            eval("live.n = 1");
        }
        screen(fmt::format("return ui.component(function() return {{ name = \"page\", {}, {} }} end)", keys, elements));
    }
    /// What is written in it
    std::string shown() {
        const auto& tree = UI::i().tree_;
        const ui::Id id = UI::i().tooltip_->element();
        std::string all;
        for (u32 n = 1; n < tree.size(); ++n) {
            all += tree.has(id) && tree[n].birth != 0 && tree.isInside(n, id.node) ? tree[n].spec.text : "";
        }
        return all;
    }
    static ui::Box box() { return UI::i().tree_[UI::i().tooltip_->element().node].box; }
};
}  // namespace

TEST_F(TooltipTest, ItComesAfterAMoment) {
    page(
        "{ name = \"a\", width = 50, height = 50, tooltip = \"first\" }, { name = \"b\", width = 50, height = 50, tooltip = \"second\" }, { name = \"c\", "
        "width = 50, height = 50, on_click = function() end }");
    test_->point("a");
    EXPECT_EQ(shown(), "");
    test_->wait(0.25F);
    EXPECT_EQ(shown(), "first");
    turn();
    EXPECT_EQ(box().pos, (vec2f{58, 0})) << "8 units on the right of it";
    test_->point("b");
    EXPECT_EQ(shown(), "second") << "the next one comes at once";
    test_->point("c");
    EXPECT_EQ(shown(), "");
    test_->wait(1.0F);
    test_->point("a");
    EXPECT_EQ(shown(), "");
}

TEST_F(TooltipTest, TheNearestOneAroundThePointedElement) {
    page(
        "{ tooltip = \"outer\", { name = \"a\", width = 50, height = 50, on_click = function() end }, { name = \"b\", width = 50, height = 50, tooltip = "
        "\"inner\" } }");
    test_->point("a");
    test_->wait(0.3F);
    EXPECT_EQ(shown(), "outer");
    test_->point("b");
    EXPECT_EQ(shown(), "inner");
}

TEST_F(TooltipTest, AFunctionIsAComponent) {
    page("{ name = \"a\", width = 50, height = 50, tooltip = function() return { { text = \"n is \" }, { text = live.n } } end }");
    test_->point("a");
    test_->wait(0.3F);
    EXPECT_EQ(shown(), "n is 1");
    run("live.n = 2");
    EXPECT_EQ(shown(), "n is 2") << "what it says stays true while it is there";
    page("{ name = \"a\", width = live.n, height = 50, tooltip = function() return { text = \"width \" .. live.n } end }");
    test_->point("a");
    test_->wait(0.3F);
    run("live.n = 50");
    EXPECT_EQ(shown(), "width 50");
    turn();
    EXPECT_EQ(box().pos.x, 58.0F) << "and it goes along";
}

TEST_F(TooltipTest, AFunctionWithSomethingFromItsComponent) {
    screen(
        "return ui.component(function() local n = live.n return { name = \"a\", width = 50, height = 50, tooltip = function() return { text = n } end } end)");
    run("live.n = 1");
    test_->point("a");
    test_->wait(0.3F);
    EXPECT_EQ(shown(), "1");
    run("live.n = 2");
    EXPECT_EQ(shown(), "2") << "the newest function is asked";
}

TEST_F(TooltipTest, WithAPadItIsTheOneOfWhatIsChosen) {
    page(
        "{ name = \"a\", width = 50, height = 50, tooltip = \"first\" }, { name = \"b\", width = 50, height = 50, disabled = true, on_click = function() end, "
        "tooltip = \"why not\" }",
        "modal = true, width = 900, height = 500");
    test_->wait(0.3F);
    EXPECT_EQ(shown(), "first");
    test_->press("ui.down");
    EXPECT_EQ(shown(), "why not");
}

TEST_F(TooltipTest, ItStaysOnTheScreenAndBesideWhatItExplains) {
    const std::string text = "tooltip = function() return { width = 300, height = 100 } end";
    page(fmt::format(
             "{{ name = \"left\", at = \"top_left\", width = 50, height = 50, {0} }}, {{ name = \"right\", at = \"right\", width = 50, height = 50, {0} }}, "
             "{{ name = \"corner\", at = \"bottom_right\", width = 50, height = 50, {0} }}, {{ name = \"wide\", at = \"top\", y = 100, width = 1900, height = "
             "50, {0} }}, "
             "{{ name = \"low\", at = \"bottom_left\", width = 1700, height = 50, {0} }}",
             text),
         "at = \"fill\"");
    const auto place = [&](std::string_view name) {
        test_->point(name);
        test_->wait(0.3F);
        const auto owner = UI::i().tree_[TestUI::find(name)].box;
        EXPECT_TRUE(box().cutTo(owner).isEmpty()) << name << " cannot be seen";
        EXPECT_TRUE(box().pos.x >= 0.0F && box().pos.y >= 0.0F && box().end().x <= 1920.0F && box().end().y <= 1080.0F) << name;
        return box().pos;
    };
    EXPECT_EQ(place("left"), (vec2f{58, 0}));
    EXPECT_EQ(place("right"), (vec2f{1870 - 8 - 300, 515}));
    EXPECT_EQ(place("corner"), (vec2f{1870 - 8 - 300, 980}));
    EXPECT_EQ(place("wide"), (vec2f{10, 158})) << "below it, because there is no room beside it";
    EXPECT_EQ(place("low"), (vec2f{0, 1030 - 8 - 100}));
}

TEST_F(TooltipTest, ATextThatWasCutShowsItself) {
    page(R"({ name = "short", width = 100, text = "short", max_lines = 1 }, { name = "long", width = 100, text = "a very <red500>long</> text", max_lines = 1 },
{ name = "row", width = 200, on_click = function() end, { name = "icon", width = 20, height = 20 }, { width = 100, text = "another very long text", max_lines = 1 } },
{ name = "explained", width = 100, text = "a very long text", max_lines = 1, tooltip = "mine" })");
    const auto text_of = [&](std::string_view name) {
        test_->point(name);
        test_->wait(0.3F);
        return shown();
    };
    EXPECT_EQ(text_of("short"), "");
    EXPECT_EQ(text_of("long"), "a very <red500>long</> text");
    EXPECT_EQ(text_of("icon"), "another very long text") << "anywhere on the row, so that a pad has it too";
    EXPECT_EQ(text_of("explained"), "mine");
}

TEST_F(TooltipTest, ItIsNoMisfitWhenItIsNew) {
    page("{ name = \"a\", width = 50, height = 50, tooltip = \"some text\" }");
    test_->point("a");
    for (int i = 0; i < 30; ++i) {
        turn();
        ASSERT_EQ(test_->misfits(), std::vector<std::string>{});
    }
    EXPECT_EQ(shown(), "some text");
}

TEST_F(TooltipTest, NothingIsClickedThroughItOrInIt) {
    page(
        "{ name = \"a\", width = 50, height = 50, tooltip = function() return { width = 200, height = 200, on_click = function() live.n = \"tooltip\" end } "
        "end }, "
        "{ name = \"b\", at = { 150, 100 }, width = 100, height = 100, on_click = function() live.n = \"b\" end }");
    test_->point("a");
    test_->wait(0.3F);
    press("mouse_left");
    release("mouse_left");
    turn();
    push({.type = input::EventType::CURSOR, .source = input::Source::MOUSE, .cursor = {150, 100}, .value = {100, 0}});
    turn();
    EXPECT_EQ(test_->pointed(), "b");
    EXPECT_EQ(eval("live.n"), "1");
}

TEST_F(TooltipTest, WithoutItsOwnerItIsGone) {
    page("live.n and { name = \"a\", width = 50, height = 50, tooltip = \"text\" }");
    test_->point("a");
    test_->wait(0.3F);
    EXPECT_EQ(shown(), "text");
    run("live.n = false");
    turn();
    EXPECT_EQ(shown(), "");
    EXPECT_EQ(UI::i().tree_.count(), 1U);
}

TEST_F(TooltipTest, MistakesInIt) {
    page(
        "{ name = \"a\", width = 50, height = 50, tooltip = function() return nil + 1 end }, { name = \"b\", width = 50, height = 50, tooltip = function() "
        "return \"text\" end }, "
        "{ name = \"c\", width = 50, height = 50, tooltip = function() ui.close(\"test/page\") return {} end }");
    test_->point("a");
    test_->wait(0.3F);
    EXPECT_EQ(takeMessages(), "test/page.lua:1: tooltip: attempt to perform arithmetic on a nil value\n");
    test_->point("b");
    test_->wait(0.3F);
    EXPECT_EQ(takeMessages(), "test/page.lua:1: tooltip: an element is a table, not \"text\". A text is { text = \"text\" }\n");
    test_->point("c");
    test_->wait(0.3F);
    EXPECT_EQ(takeMessages(), "test/page.lua:1: tooltip: ui.close is called while the screen is described. Do that in a handler\n");
    EXPECT_TRUE(has("page"));
}

TEST_F(TooltipTest, ANewFunctionChangesTheSameTooltip) {
    start();
    eval("live.n = 1");
    screen(R"(return ui.component(function() local n = live.n return { name = "a", width = 50, height = 50,
	tooltip = function() return { text = n, enter = { opacity = 0, time = 9 } } end, { name = "b", width = 10, height = 10, tooltip = function() return { text = "b" } end } } end))");
    test_->point("a");
    test_->wait(0.3F);
    const ui::Id id = UI::i().tooltip_->element();
    ASSERT_NE(id.birth, 0U);
    run("live.n = 2");
    EXPECT_EQ(shown(), "2");
    EXPECT_EQ(UI::i().tooltip_->element(), id) << "otherwise it would begin its `enter` again";
    test_->wait(1.1F);  // ui.check runs everything once per second.
    EXPECT_EQ(UI::i().tooltip_->element(), id);
    test_->point("b");
    turn();
    EXPECT_EQ(shown(), "b");
    EXPECT_NE(UI::i().tooltip_->element(), id) << "that is another one";
    EXPECT_EQ(messages(), "");
}

TEST_F(TooltipTest, ItGoesWhereItWas) {
    page("{ name = \"a\", width = 50, height = 50, tooltip = function() return { text = \"x\", exit = { opacity = 0, time = 0.5 } } end }",
         "at = \"center\", width = 100, height = 50");
    test_->point("a");
    test_->wait(0.3F);
    turn();
    const auto place = [] {
        const auto* const last = UI::i().stage_.parts().back();
        return last->is_leaving || last->kind == ui::Stage::Part::Kind::TOOLTIP ? last->items[0].box.pos : vec2f{-1.0F};
    };
    const vec2f before = place();
    EXPECT_GT(before.x, 500.0F);
    push({.type = input::EventType::CURSOR, .source = input::Source::MOUSE, .cursor = {5, 5}, .value = {-100, -100}});
    turn();
    turn();
    ASSERT_TRUE(UI::i().stage_.parts().back()->is_leaving);
    EXPECT_EQ(place(), before);
}

TEST_F(TooltipTest, ItGoesWhereItWasWhenItsOwnerIsGone) {
    start();
    eval("live.on = true");
    page("live.on and { name = \"a\", width = 50, height = 50, tooltip = function() return { text = \"x\", exit = { opacity = 0, time = 0.5 } } end }",
         "at = \"center\", width = 100, height = 50");
    test_->point("a");
    test_->wait(0.3F);
    turn();
    const vec2f before = UI::i().stage_.parts().back()->items[0].box.pos;
    EXPECT_GT(before.x, 500.0F);
    eval("live.on = false");
    turn();
    turn();
    turn();
    const auto& part = *UI::i().stage_.parts().back();
    ASSERT_TRUE(part.is_leaving);
    EXPECT_EQ(part.kind, ui::Stage::Part::Kind::TOOLTIP);
    EXPECT_EQ(part.items[0].box.pos, before);
}

/// Its element is a new one then, and never one of the screen.
TEST_F(TooltipTest, ItBecomesAnotherElement) {
    write("test/big.lua", "return ui.component(function() return { width = 90, height = 20 } end)");
    write("test/small.lua", "return ui.component(function() return { width = 30, height = 20 } end)");
    start();
    eval("live.rare = false");
    page("{ name = \"a\", width = 50, height = 50, tooltip = function() return live.rare and require(\"test/big\"){} or require(\"test/small\"){} end }");
    test_->point("a");
    test_->wait(0.3F);
    turn();
    ASSERT_EQ(box().size.x, 30.0F);
    eval("live.rare = true");
    for (int i = 0; i < 3; ++i) {
        turn();
        const auto& part = *UI::i().stage_.parts().back();
        EXPECT_EQ(part.kind, ui::Stage::Part::Kind::TOOLTIP) << i;
        EXPECT_EQ(part.items[0].box.pos, (vec2f{58, 0})) << i;
        EXPECT_EQ(part.items[0].box.size.x, 90.0F) << i;
    }
}

TEST_F(TooltipTest, AMistakeWhileItIsCompared) {
    start();
    eval("live.n = 1");
    screen(R"(local bad = { __eq = function() error("no") end }
return ui.component(function() return { name = "a", width = 50, height = 50, tooltip = function() return { text = live.n, scroll_reset = setmetatable({}, bad) } end } end))");
    test_->point("a");
    test_->wait(1.5F);
    EXPECT_TRUE(messages().contains("no"));
    std::ignore = UI::i().check_.set(false);
    int runs = 0;
    test_->function("count", [&] { ++runs; });
    screen("local part = ui.component(function() G.count() return {} end)\nreturn ui.component(function() return { width = live.n, part{} } end)");
    runs = 0;
    run("live.n = 2");
    EXPECT_EQ(runs, 0) << "the check has ended, so nothing runs without a reason";
}
