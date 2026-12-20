#include <SDL3/SDL_hints.h>
#include <SDL3/SDL_mouse.h>
#include <gtest/gtest.h>
#include <spdlog/fmt/fmt.h>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "UITest.h"
#include "mle/core/CVar.h"
#include "mle/core/Console.h"
#include "mle/core/Service.h"
#include "mle/input/Input.h"
#include "mle/ui/Tree.h"
#include "mle/ui/UI.h"
#include "mle/utils/String.h"
#include "mle/utils/Types.h"
#include "mle/window/Window.h"

using input::EventType;
using input::Source;

namespace {
/// The settings page with the real window, on a display of SDL that exists only in memory
class SettingsTest : public GameUITest, public ::testing::WithParamInterface<bool> {
  protected:
    [[nodiscard]] static bool usesPad() { return GetParam(); }

    void SetUp() override {
        GameUITest::SetUp();
        write("test/settings.lua", "return ui.component(function() return require(\"mle/ui/settings\"){ on_close = ui.close } end)");
        cvars_.emplace();
        start();
        SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
        window_.emplace(Window::CI{.title = "Test"});
        ASSERT_EQ(window_->result(), Result::OK) << Window::error();
        ASSERT_EQ(Window::i().apply({.mode = WindowMode::WINDOWED, .size = {640, 480}}), Result::OK);
        test_->open("test/settings");
    }
    void TearDown() override {
        EXPECT_EQ(messages(), "");
        test_->screens_.clear();
        window_.reset();
        stop();
    }
    void pad(std::string_view actions) {
        for (const auto action : split(actions, ' ')) {
            test_->press(fmt::format("ui.{}", action));
        }
    }
    static std::string valueOf(std::string_view name) { return Console::i().find(name)->toString(); }

    std::optional<ServiceScope<Window>> window_;
};
}  // namespace

INSTANTIATE_TEST_SUITE_P(Devices, SettingsTest, ::testing::Bool(), [](const auto& info) { return info.param ? "Pad" : "Mouse"; });

TEST_P(SettingsTest, EveryKindOfValue) {
    EXPECT_EQ(test_->pointed(), "window.size");
    if (usesPad()) {
        pad("down down accept");
        EXPECT_EQ(valueOf("game.flashes"), "false");
        pad("left");
        EXPECT_EQ(valueOf("game.flashes"), "true");
        pad("down right");
        EXPECT_EQ(valueOf("ui.scale"), "1.05");
        pad("next_tab");
        EXPECT_EQ(test_->pointed(), "audio.volume.master");
        pad("left left");
        EXPECT_EQ(valueOf("audio.volume.master"), "0.7");
        pad("down down down accept");
    } else {
        test_->click("game.flashes");
        EXPECT_EQ(valueOf("game.flashes"), "false");
        test_->click("game.flashes");
        test_->click("ui.scale/2");  // The middle of the slider
        EXPECT_EQ(valueOf("ui.scale"), "1.1");
        test_->click("audio");
        const vec2f begin = test_->rect("audio.volume.master/2").pos();
        const f32 width = test_->rect("audio.volume.master/2").width() - 28.0F;
        test_->point("audio.volume.master/2");
        press("mouse_left");
        turn();
        EXPECT_EQ(valueOf("audio.volume.master"), "0.5");
        const f32 pixels = UI::i().pixels();
        push({.type = EventType::CURSOR, .source = Source::MOUSE, .cursor = (begin + vec2f{14.0F + width * 0.7F, 5.0F}) * pixels, .value = {50, 0}});
        turn();
        EXPECT_EQ(valueOf("audio.volume.master"), "0.7") << "it counts while the mouse holds it";
        release("mouse_left");
        turn();
        test_->click("restore");
    }
    EXPECT_EQ(valueOf("audio.volume.master"), "0.8") << "back to the defaults of this page";
    EXPECT_NE(valueOf("ui.scale"), "1") << "and not of the others";
}

TEST_P(SettingsTest, ThePointerIsOnlySeenByWhoUsesIt) {
    if (usesPad()) {
        pad("down");
        EXPECT_FALSE(SDL_CursorVisible());
        test_->close("test/settings");
        EXPECT_TRUE(SDL_CursorVisible()) << "now it is up to the game";
    } else {
        test_->point("ui.scale");
        EXPECT_TRUE(SDL_CursorVisible());
    }
}

TEST_P(SettingsTest, ANewSizeHasToBeConfirmed) {
    const auto choose_size = [&] {
        if (usesPad()) {
            pad("accept");
            EXPECT_TRUE(has("choices"));
            pad("down down down down down down accept");
        } else {
            test_->click("window.size");
            EXPECT_TRUE(has("choices"));
            test_->click("choices/1");
        }
    };
    choose_size();
    EXPECT_EQ(valueOf("window.size"), "1024 x 768") << "it counts at once";
    EXPECT_FALSE(has("choices"));
    ASSERT_TRUE(has("question"));
    EXPECT_EQ(test_->text("question/1").substr(0, 15), "Keep this size?");
    if (usesPad()) {
        EXPECT_EQ(test_->pointed(), "no");
        pad("accept");
    } else {
        test_->click("no");
    }
    turn();
    EXPECT_EQ(valueOf("window.size"), "640 x 480");
    EXPECT_FALSE(has("question"));

    choose_size();
    test_->wait(1.0F);
    EXPECT_TRUE(test_->text("question/1").starts_with("Keep this size? 1"));
    test_->wait(14.5F);
    EXPECT_EQ(valueOf("window.size"), "640 x 480") << "nobody has said anything";
    EXPECT_FALSE(has("question"));
}

TEST_P(SettingsTest, NumbersToChooseFrom) {
    Window::i().refresh_rate_.setChoices({"0", "59.94", "144"});
    write("ui/settings_pages.lua", "return { { id = \"video\", \"window.refresh_rate\" } }");
    reload();
    EXPECT_EQ(test_->text("window.refresh_rate/2/1"), "Highest");
    if (usesPad()) {
        pad("right");
    } else {
        test_->click("window.refresh_rate");
        test_->click("choices/2");
    }
    EXPECT_EQ(test_->text("window.refresh_rate/2/1"), "59.94");
    EXPECT_EQ(valueOf("window.refresh_rate"), "59.94");

    const CVar<f32> without_end{"test.speed", 1.0F, ""};
    write("ui/settings_pages.lua", "return { { id = \"video\", \"test.speed\" } }");
    reload();
    EXPECT_TRUE(takeMessages().contains("test.speed cannot be a slider, because this CVar has no .min and .max"));

    const CVar<std::string> any_text{"test.name", "a", ""};
    write("ui/settings_pages.lua", "return { { id = \"video\", \"test.name\" } }");
    reload();
    EXPECT_TRUE(takeMessages().contains("test.name is a text without choices, so there is nothing that the player could choose"));
}

/// The player has pulled the window, or it is as large as the display.
TEST_P(SettingsTest, ASizeThatIsNotInTheList) {
    ASSERT_EQ(Window::i().apply({.mode = WindowMode::BORDERLESS}), Result::OK);
    test_->update();
    Window::i().size_.setChoices({"800 x 600", "1024 x 768"});
    write("ui/settings_pages.lua", "return { { id = \"video\", \"window.size\" } }");
    reload();
    ASSERT_EQ(Window::i().size_.set(std::string{}), Result::OK);
    test_->update();
    EXPECT_EQ(test_->text("window.size/2/1"), "Automatic");
    if (usesPad()) {
        pad("right");
        EXPECT_EQ(valueOf("window.size"), "") << "Nobody knows what is next to it.";
        EXPECT_TRUE(test_->has("choices")) << "but the player can choose";
    }
}

/// And no message says that a text is missing.
TEST_P(SettingsTest, WhatTheEngineHasGetsATextToo) {
    write("ui/settings_pages.lua", "return { { id = \"video\", \"window.display\", \"input.game.dash\" } }");
    reload();
    EXPECT_EQ(test_->text("window.display/2/1"), "Primary");
    eval("C.input.rebind('game.dash', 'f3')");
    test_->point("input.game.dash");
    test_->wait(0.4F);
    const auto& tree = UI::i().tree_;
    std::string all;
    for (u32 n = 1; n < tree.size(); ++n) {
        all += tree[n].birth != 0 ? tree[n].spec.text : "";
    }
    EXPECT_TRUE(all.contains("Also used for: Performance")) << all;
}

TEST_P(SettingsTest, AnotherKeyForAnAction) {
    if (usesPad()) {
        pad("next_tab next_tab");
        EXPECT_EQ(test_->pointed(), "input.game.dash");
        pad("accept");
    } else {
        test_->click("controls");
        test_->click("input.game.dash");
    }
    EXPECT_EQ(test_->text("input.game.dash/2"), "Press a key ...");
    const auto* const key = usesPad() ? "pad:x" : "q";
    press(key);
    turn();
    release(key);
    test_->wait(0.05F);
    EXPECT_EQ(valueOf("input.game.dash"), usesPad() ? "space, pad:x" : "q, pad:a");
    EXPECT_EQ(test_->text("input.game.dash/2"), usesPad() ? "X" : "Q");
    EXPECT_NE(look("input.game.dash/2").color, look("input.game.use/2").color) << "skill_1 has the same key";
    test_->wait(0.3F);
    EXPECT_TRUE(has("tooltip")) << "it says for what else";

    if (usesPad()) {
        pad("accept");
    } else {
        test_->click("input.game.dash");
    }
    test_->press("escape");
    EXPECT_EQ(valueOf("input.game.dash"), usesPad() ? "space, pad:x" : "q, pad:a") << "the player does not want to";
    EXPECT_TRUE(has("restore")) << "and the page is still open";
}
