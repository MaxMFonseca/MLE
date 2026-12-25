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
/// The screens of a whole game, played to the end: once with the mouse and once with a pad. Both have to come to the same result.
class PlayTest : public GameUITest, public ::testing::WithParamInterface<bool> {
  protected:
    [[nodiscard]] static bool usesPad() { return GetParam(); }

    void open(const std::string& module, const std::string& data_name = "", const std::vector<std::string>& mods = {}) {
        for (const auto& mod : mods) {
            installMod(mod);
        }
        startGame();
        eval(
            "live.log = '' for name in pairs({ accept = 1, refuse = 1, close = 1, play_game = 1, show_achievements = 1, model_preview = 1, show_credits = 1, "
            "select_skill = 1, buy_skill_node = 1, refund_skill_node = 1, empty_socket = 1, fill_socket = 1, craft = 1 }) do G[name] = function(...) "
            "live.log = live.log .. table.concat({ name, ... }, ' ') .. '; ' end end");
        data(data_name);
        test_->open(module);
        EXPECT_EQ(messages(), "");
    }
    void TearDown() override {
        if (test_) {
            EXPECT_EQ(messages(), "");
        }
        GameUITest::TearDown();
    }
    /// What the game was told
    std::string log() {
        const auto all = eval("live.log");
        eval("live.log = ''");
        return all == "\"\"" ? "" : all.substr(1, all.size() - 3);
    }
    /// Presses these, one after the other: "down down accept"
    void pad(std::string_view actions) {
        for (const auto action : split(actions, ' ')) {
            test_->press(fmt::format("ui.{}", action));
        }
    }
    void padOrClick(std::string_view actions, std::string_view element) { usesPad() ? pad(actions) : test_->click(element); }
};
}  // namespace

INSTANTIATE_TEST_SUITE_P(Devices, PlayTest, ::testing::Bool(), [](const auto& info) { return info.param ? "Pad" : "Mouse"; });

TEST_P(PlayTest, MainMenu) {
    open("ui/main_menu");
    EXPECT_EQ(test_->pointed(), "play");
    padOrClick("accept", "play");
    padOrClick("down accept", "achievements");
    padOrClick("down accept", "gallery");
    EXPECT_EQ(log(), "play_game; show_achievements; model_preview;");
    EXPECT_EQ(look("gallery").shift.x, 8.0F) << "hover for both";
    padOrClick("down accept", "settings");
    ASSERT_TRUE(has("restore"));
    padOrClick("back", "back");
    EXPECT_FALSE(has("restore"));
    if (usesPad()) {
        EXPECT_EQ(test_->pointed(), "settings") << "where the player was before";
    }
    padOrClick("down accept", "credits");
    EXPECT_EQ(log(), "show_credits;");
    padOrClick("down", "quit");
    EXPECT_EQ(test_->pointed(), "quit");
}

TEST_P(PlayTest, SkillChoice) {
    open("ui/game/skill_choice", "choice");
    padOrClick("right accept", "option 2");
    padOrClick("right accept", "option 3");
    padOrClick("left left accept", "option 1");
    EXPECT_EQ(log(), "select_skill 2; select_skill 3; select_skill 1;");
}

TEST_P(PlayTest, Dialogue) {
    startGame();
    eval("live.log = '' G.accept = function() live.log = live.log .. 'accept; ' end G.refuse = function() live.log = live.log .. 'refuse; ' end");
    const auto hnd = UI::i().open("test/dialogue");
    test_->wait(0.5F);
    if (!usesPad()) {
        const vec2f middle = test_->rect("dialogue").center();
        push({.type = EventType::CURSOR, .source = Source::MOUSE, .cursor = middle, .value = middle});
        turn();
    }
    const auto next = [&] {
        const auto* const button = usesPad() ? "pad:a" : "mouse_left";
        press(button);
        turn();
        release(button);
        turn();
        turn();
    };
    const auto shown = [] { return item("text").letters; };
    const u32 all = as<u32>(UI::i().tree_[TestUI::find("text")].spec.letters.size());
    EXPECT_LT(shown(), all / 2);
    next();
    EXPECT_EQ(shown(), all) << "the first press shows the whole line";
    EXPECT_TRUE(test_->text("text").starts_with("I found this"));
    next();
    EXPECT_TRUE(test_->text("text").starts_with("Will you go?"));
    next();
    test_->wait(0.4F);
    ASSERT_TRUE(has("choices"));
    padOrClick("right accept", "choices/2");
    EXPECT_EQ(log(), "refuse;");
    EXPECT_EQ(messages(), "");
}

TEST_P(PlayTest, SkillTree) {
    open("test/tree", "tree");
    EXPECT_EQ(test_->pointed(), "n0") << "with the mouse too, because nobody has moved it yet";
    if (usesPad()) {
        pad("right accept alt");
    } else {
        test_->click("n1");
        test_->rightClick("n1");
    }
    EXPECT_EQ(log(), "buy_skill_node n1; refund_skill_node n1;");
}

TEST_P(PlayTest, Collection) {
    open("test/collection", "collection");
    EXPECT_EQ(test_->pointed(), "entry0");
    EXPECT_FALSE(has("details"));
    if (usesPad()) {
        pad("up accept");
    } else {
        test_->click("filter");
    }
    test_->type("golden bear");
    EXPECT_FALSE(has("entry0"));
    EXPECT_TRUE(has("entry18"));
    EXPECT_TRUE(has("entry418"));
    if (usesPad()) {
        pad("down down accept");
        EXPECT_EQ(test_->pointed(), "entry118");
    } else {
        test_->click("entry118");
    }
    EXPECT_EQ(test_->text("title"), "Golden Bear 2");
    test_->click("filter");
    test_->press("ctrl+a");
    test_->type("nobody");
    EXPECT_EQ(test_->text("title"), "Golden Bear 2") << "the choice is kept";
    EXPECT_TRUE(UI::i().field_->isActive()) << "and typing goes on";
}

TEST_P(PlayTest, Relics) {
    open("test/relics", "relics");
    const auto place_of = [&](const std::string& id) {
        return eval(fmt::format("local r = table.where(live.relics, function(r) return r.id == '{}' end)[1] return r.x and r.x .. ' ' .. r.y or 'list'", id));
    };
    EXPECT_EQ(place_of("a"), "\"2 2\"");
    if (usesPad()) {
        while (test_->pointed() != "a") {
            pad("left");
            ASSERT_NE(test_->pointed(), "");
        }
        pad("accept");
        EXPECT_NE(eval("live.drag"), "false");
        const auto over = [&] { return eval("live.drag.over.x .. ' ' .. live.drag.over.y"); };
        for (int i = 0; i < 20 && over() != "\"1 5\""; ++i) {
            const auto now = over();
            pad(now[1] > '1' ? "left" : now[3] < '5' ? "down" : "up");
        }
        ASSERT_EQ(over(), "\"1 5\"");
        EXPECT_EQ(eval("live.drag.ok"), "true");
        pad("accept");
        EXPECT_EQ(test_->pointed(), "a");
    } else {
        // The cell in the first column and fifth row, below the middle of the box
        const vec2f box = test_->rect("box").pos();
        test_->point("a");
        press("mouse_left");
        turn();
        push({.type = EventType::CURSOR, .source = Source::MOUSE, .cursor = box + vec2f{32, 4 * 64 + 32}, .value = {-64, 128}});
        turn();
        turn();
        EXPECT_EQ(eval("live.drag.ok"), "true");
        release("mouse_left");
        turn();
    }
    EXPECT_EQ(eval("live.drag"), "false");
    EXPECT_EQ(place_of("a"), "\"1 5\"");

    if (usesPad()) {
        pad("alt");
    } else {
        test_->rightClick("a");
    }
    EXPECT_EQ(place_of("a"), "\"list\"") << "a right click takes it out";
    test_->rightClick("g1");
    if (usesPad()) {  // The first press shows what is chosen now.
        pad("up");
    }
    ASSERT_TRUE(has("crafting"));
    test_->wait(0.5F);
    if (usesPad()) {
        EXPECT_EQ(test_->pointed(), "m1") << "the materials have `first`";
        EXPECT_EQ(test_->text("message"), "What material 1 does") << "on_hover for a pad";
        pad("right accept");
    } else {
        test_->click("m2");
    }
    EXPECT_EQ(log(), "fill_socket m2;");
    if (usesPad()) {
        pad("back");
    } else {
        test_->press("escape");
    }
    EXPECT_FALSE(has("crafting"));
}

TEST_P(PlayTest, AModWithAButtonAndAPage) {
    open("ui/main_menu", "hud", {"bob_arena", "ana_gold"});
    padOrClick("down accept", "arena");
    EXPECT_TRUE(has("test/bob") || has("back"));
    padOrClick("back", "back");
    EXPECT_FALSE(has("back"));
    if (usesPad()) {
        EXPECT_EQ(test_->pointed(), "arena");
        pad("up");
        EXPECT_EQ(test_->pointed(), "play");
    }
}

TEST_P(PlayTest, Hud) {
    startGame();
    data("hud");
    const auto game = Input::i().pushContext("game");
    test_->open("ui/game/hud");
    EXPECT_EQ(test_->pointed(), "");
    press("pad:a");
    turn();
    EXPECT_TRUE(Input::i().action("game.dash").pressed()) << "the game has the keys";
    release("pad:a");
    test_->point("skills/q");
    test_->wait(0.3F);
    EXPECT_TRUE(has("tooltip"));
    press("mouse_left");
    turn();
    EXPECT_TRUE(Input::i().held(Source::MOUSE_LEFT)) << "a shot over a skill icon is a shot";
    release("mouse_left");
    run("live.messages = { live.messages[2], { id = 9, text = \"new\" } }");
    test_->wait(1.0F);
    EXPECT_EQ(messages(), "");
}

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
