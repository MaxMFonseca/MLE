#include <gtest/gtest.h>
#include <spdlog/fmt/fmt.h>

#include <string>
#include <string_view>
#include <tuple>

#include "UITest.h"
#include "mle/input/Input.h"
#include "mle/lua/ToString.h"
#include "mle/ui/UI.h"
#include "mle/ui/View.h"
#include "mle/utils/Types.h"

using input::EventType;
using input::Source;

namespace {
/// What a game asks for in its update, between the two halves of the UI
class ViewTest : public UITest {
  protected:
    void page(const std::string& elements, const std::string& keys = "at = \"top_left\", width = 1000, height = 600") {
        if (!test_) {
            start();
            eval("live.data = 5 live.on = true");
        }
        screen(fmt::format("return ui.component(function() return {{ name = \"page\", {}, {} }} end)", keys, elements));
    }
    /// One turn. Returns what the game sees of the view.
    static ui::View turnAndLook(std::string_view name = "map", f32 dt = 1.0F / 60.0F) {
        Input::i().begin();
        UI::i().handle(Input::i().events());
        const auto* const view = UI::i().view(name);
        const ui::View seen = view != nullptr ? *view : ui::View{};
        Input::i().update(dt);
        Input::i().end();
        UI::i().update(dt);
        return seen;
    }
    static void move(f32 x, f32 y) {
        push({.type = EventType::CURSOR, .source = Source::MOUSE, .cursor = {x, y}, .value = vec2f{x, y} - Input::i().cursor().pos});
    }
};
}  // namespace

TEST_F(ViewTest, OnlyWhatCanBeSeenIsThere) {
    page(
        R"(live.on and { view = "map", width = 200, height = 100, view_data = { live.data } }, { view = "hidden", width = 0, height = 10 }, { opacity = 0, { view = "clear", width = 10, height = 10 } },
{ width = 100, height = 50, scroll = "y", { width = 10, height = 100 }, { view = "below", width = 10, height = 10 } }, { width = 300, height = 40, view = "map" })");
    const auto* const view = UI::i().view("map");
    ASSERT_NE(view, nullptr);
    EXPECT_EQ(view->size, (vec2f{200, 100})) << "of several it is the first";
    EXPECT_EQ(view->pixels, (vec2u{200, 100}));
    EXPECT_EQ(lua::toString(view->data), "{ 5 }");
    for (const auto* name : {"hidden", "clear", "below", "nothing"}) {
        EXPECT_EQ(UI::i().view(name), nullptr) << name;
    }
    run("live.data = 6");
    EXPECT_EQ(lua::toString(UI::i().view("map")->data), "{ 6 }");
    std::ignore = UI::i().scale_.set(0.7F);
    test_->resize({3840, 2160});
    EXPECT_EQ(UI::i().view("map")->pixels, (vec2u{280, 140}));
    run("live.on = false");
    EXPECT_EQ(UI::i().view("map")->size, (vec2f{300, 40}));
}

TEST_F(ViewTest, TheMousePullsIt) {
    page("{ name = \"x\", view = \"map\", at = { 200, 200 }, width = 200, height = 200 }");
    move(150, 160);
    auto view = turnAndLook();
    EXPECT_TRUE(view.pointed);
    EXPECT_FALSE(view.held);
    EXPECT_EQ(view.mouse, (vec2f{50, 60}));
    EXPECT_EQ(view.pulled, vec2f{});
    press("mouse_left");
    move(152, 160);
    move(170, 150);
    view = turnAndLook();
    EXPECT_TRUE(view.held);
    EXPECT_EQ(view.pulled, (vec2f{20, -10}));
    EXPECT_TRUE(Input::i().held(Source::MOUSE_LEFT)) << "the press is for the game too, because it has no on_click";
    EXPECT_EQ(turnAndLook().pulled, vec2f{});
    move(900, 150);
    view = turnAndLook();
    EXPECT_EQ(view.pulled.x, 730.0F) << "also when the mouse has left it";
    EXPECT_FALSE(view.pointed);
    release("mouse_left");
    move(100, 100);
    view = turnAndLook();
    EXPECT_FALSE(view.held);
    EXPECT_EQ(view.pulled, vec2f{});
}

TEST_F(ViewTest, TheWheelGoesToWhatIsUnderIt) {
    page(
        "{ name = \"x\", view = \"map\", width = 200, height = 200 }, { width = 200, height = 200, scroll = \"y\", { view = \"list\", width = 200, height = "
        "500 } }");
    move(50, 50);
    push({.type = EventType::AXIS, .source = Source::WHEEL, .value = {2.0F, 0.0F}});
    EXPECT_EQ(turnAndLook().wheel, 2.0F);
    EXPECT_EQ(Input::i().value(Source::WHEEL).x, 0.0F);
    EXPECT_EQ(turnAndLook().wheel, 0.0F);
    move(50, 250);
    push({.type = EventType::AXIS, .source = Source::WHEEL, .value = {-1.0F, 0.0F}});
    EXPECT_EQ(turnAndLook("list").wheel, 0.0F) << "the area scrolls";
}

TEST_F(ViewTest, AControlAboveItTakesTheMouse) {
    page("{ view = \"map\", width = 200, height = 200, { name = \"button\", width = 50, height = 50, on_click = function() end } }");
    move(20, 20);
    press("mouse_left");
    EXPECT_FALSE(turnAndLook().pointed);
    move(60, 20);
    EXPECT_EQ(turnAndLook().pulled, vec2f{});
}

TEST_F(ViewTest, TheStickTurnsTheFirstOneOfAPage) {
    const auto stick = [](vec2f to) { push({.type = EventType::AXIS, .source = Source::PAD_RSTICK, .value = to}); };
    const std::string button = "{ name = \"button\", width = 50, height = 50, on_click = function() end }";
    page("{ view = \"map\", width = 200, height = 200 }, { view = \"other\", width = 200, height = 200 }, " + button,
         "modal = true, width = 900, height = 900");
    stick({1.0F, 0.5F});
    turnAndLook("map", 0.1F);
    const auto view = turnAndLook("map", 0.1F);
    EXPECT_GT(view.pulled.x, 0.0F);
    EXPECT_NEAR(view.pulled.y, view.pulled.x * -0.5F, 0.01F) << "up is up";
    EXPECT_EQ(turnAndLook("other", 0.1F).pulled, vec2f{});
    stick({});
    turnAndLook();
    EXPECT_EQ(turnAndLook().pulled, vec2f{});

    page("{ view = \"map\", width = 200, height = 200 }, { width = 200, height = 100, scroll = \"y\", " + button + ", { width = 10, height = 500 } }",
         "modal = true, width = 900, height = 900");
    stick({0.0F, -1.0F});
    turnAndLook("map", 0.1F);
    EXPECT_EQ(turnAndLook("map", 0.1F).pulled, vec2f{}) << "the chosen element is in an area that moves";
}
