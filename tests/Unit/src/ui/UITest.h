#pragma once

#include <gtest/gtest.h>
#include <spdlog/fmt/fmt.h>

#include <cmath>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "World.h"
#include "mle/lua/Lua.h"
#include "mle/lua/ToString.h"
#include "mle/math/Types.h"
#include "mle/ui/Box.h"
#include "mle/ui/TestUI.h"
#include "mle/ui/Tree.h"
#include "mle/ui/UI.h"
#include "mle/utils/String.h"
#include "mle/utils/Types.h"

/// So much of a picture that everybody can see how large it is
inline std::string png(u32 width, u32 height) {
    std::string file = "\x89PNG\r\n\x1A\n";
    const auto add = [&](u32 number) {
        for (const u32 shift : {24U, 16U, 8U, 0U}) {
            file += as<char>(number >> shift & 0xFFU);
        }
    };
    add(13);
    file += "IHDR";
    add(width);
    add(height);
    file += std::string{"\x08\x06\0\0\0", 5};
    add(0);
    add(0);
    return file + "IDAT";
}

/// A game with screens in an empty folder, and the UI that shows them. screen() or start() starts it.
class UITest : public ::testing::Test {
  protected:
    World world_;
    std::unique_ptr<TestUI> test_;
    std::vector<ui::ScreenHnd> screens_;

    void TearDown() override { stop(); }

    void start(const std::vector<std::string>& args = {}) {
        stop();
        world_.start(args);
        test_ = std::make_unique<TestUI>();
    }
    void stop() {
        screens_.clear();
        test_.reset();
        world_.stop();
    }

    /// Writes a file of the game, before the start or while it runs.
    void write(const std::string& file, std::string_view content) { world_.write("game/" + file, content); }
    /// What the main loop does with changed files. Returns the names of those that have run again.
    std::vector<std::string> reload() {
        const auto changed = World::takeChanged();
        Mods::i().check(changed);
        const auto ran = test_->lua().reload(changed);
        UI::i().runAll();
        test_->wait(0.01F);
        return ran;
    }

    /// Opens a new screen with this code: test/page.lua. The one from the last time is closed.
    void screen(std::string_view code) {
        write("test/page.lua", code);
        if (test_) {
            test_->screens_.clear();
            reload();
        } else {
            start();
        }
        test_->open("test/page");
    }

    /// The value of some Lua code as a text
    std::string eval(const std::string& code) {
        const auto value_r = test_->lua().run(code);
        return value_r ? lua::toString(*value_r) : "error";
    }
    /// Runs Lua code like a handler, and then an update.
    void run(const std::string& code) {
        eval(code);
        test_->wait(0.01F);
    }
    /// All messages in one text, each with a line break
    [[nodiscard]] std::string messages() const {
        std::string all;
        for (const auto& message : test_->messages()) {
            all += message + "\n";
        }
        return all;
    }
    std::string takeMessages() {
        auto all = messages();
        test_->lua().clearErrors();
        return all;
    }

    /// Where these elements are on a screen with so many units: "a 10 10 100 50, b 10 65 50 24*75". *75: its letters have 75 % of their size.
    static std::string places(std::string_view names, vec2f screen = UI::i().screen()) {
        std::string all;
        for (const auto name : split(names, ' ')) {
            const u32 n = TestUI::find(name);
            if (n == ui::NONE) {
                return fmt::format("there is no {}", name);
            }
            const auto box = ui::boxOf(UI::i().tree_, n, screen);
            const auto rounded = [](f32 v) { return std::round(v * 100.0F) / 100.0F + 0.0F; };
            const f32 shrink = UI::i().tree_[n].text.shrink();
            all += fmt::format("{}{} {} {} {} {}{}", all.empty() ? "" : ", ", name, rounded(box.pos.x), rounded(box.pos.y), rounded(box.size.x),
                               rounded(box.size.y), shrink < 1.0F ? fmt::format("*{}", std::lround(shrink * 100.0F)) : "");
        }
        return all;
    }
};

/// The same with the screens of a whole game, those in tests/Unit/res/game, and their pictures.
class GameUITest : public UITest {
  protected:
    void SetUp() override {
        std::filesystem::copy(MLE_TEST_RES "/game", world_.dir / "game", std::filesystem::copy_options::recursive);
        write("camp/1.png", png(5120, 2880));
        write("ui/Logo.png", png(1000, 500));
        write("ui/Resonator.png", png(1000, 1000));
        write("ui/crafting_page_9s.png", png(300, 300));
        write("ui/relic_box_slot.png", png(64, 64));
        write("ui/relic_box_slot_blocked.png", png(64, 64));
        write("icons/gold.png", png(64, 64));
        write("icons/dash.png", png(256, 256));
        write("portraits/violet.png", png(501, 250));
        for (const auto* name : {"arc", "fireball", "volley"}) {
            write(fmt::format("icons/skills/{}.png", name), png(256, 256));
        }
        for (const auto* color : {"green", "violet", "player"}) {
            for (int i = 1; i <= 4; ++i) {
                write(fmt::format("relics/{}{}.png", color, i), png(128, 128));
            }
        }
    }

    /// The player has this mod of tests/Unit/res/mods.
    void installMod(const std::string& id) {
        world_.write("user/mods/" + id + "/mod.txt", "id = " + id + "\nversion = 1.0\ngame = 1.4\n");
        std::filesystem::copy(Path{MLE_TEST_RES "/mods"} / id, world_.dir / "user/mods" / id, std::filesystem::copy_options::recursive);
    }

    /// Runs a file of the folder data. They set what the game sets in every update.
    void data(const std::string& name) { name.empty() ? "" : eval(World::text("data/" + name + ".lua")); }
    void startGame(const std::vector<std::string>& args = {}) {
        start(args);
        UI::i().keys_->marks_.key = [](std::string_view) { return std::string{"E"}; };
        data("engine");
    }
};
