#include <gtest/gtest.h>
#include <spdlog/fmt/fmt.h>

#include <string>
#include <string_view>
#include <vector>

#include "UITest.h"
#include "mle/lua/TableWriter.h"
#include "mle/ui/UI.h"
#include "mle/utils/Types.h"

namespace {
/// Files of a real game and of mods change while its screens are open.
class UIReloadTest : public GameUITest {
  protected:
    static usize count() { return UI::i().tree_.count(); }
    static const ui::Spec& spec(std::string_view element) { return UI::i().tree_[TestUI::find(element)].spec; }
    /// How many elements have this name
    static int countOf(const std::string& name) {
        int ret = 0;
        for (u32 n = 1; n < UI::i().tree_.size(); ++n) {
            ret += UI::i().core_->call<std::string>("path", n).value_or("").ends_with("> " + name) ? 1 : 0;
        }
        return ret;
    }

    /// Changes a part of a file. Its first folder is game or user.
    void replace(const std::string& file, std::string_view from, std::string_view to) {
        auto text = contentOf(file);
        const usize at = text.find(from);
        ASSERT_NE(at, std::string::npos) << from << " is not in " << file;
        world_.write(file, text.replace(at, from.size(), to));
        reload();
    }
    void addTo(const std::string& file, std::string_view code) {
        world_.write(file, contentOf(file) + std::string{code});
        reload();
    }
    [[nodiscard]] std::string contentOf(const std::string& file) const {
        std::ifstream stream{world_.dir / file, std::ios::binary};
        return {std::istreambuf_iterator<char>{stream}, {}};
    }
    void openMenu() {
        startGame();
        data("hud");
        test_->open("ui/main_menu");
    }
};
}  // namespace

TEST_F(UIReloadTest, WhatIsOpenStaysOpen) {
    openMenu();
    EXPECT_EQ(count(), 12U);
    test_->click("settings");
    test_->click("audio");
    const usize open = count();
    EXPECT_GT(open, 30U);
    EXPECT_TRUE(test_->has("audio.volume.music"));

    write("mle/ui/theme.patch.lua", "require(\"mle/ui/theme\").button = table.merged(require(\"mle/ui/theme\").button, { radius = 9 })");
    reload();
    EXPECT_EQ(count(), open) << "another theme";
    EXPECT_EQ(spec("back").look.radius, 9.0F);
    replace("game/ui/main_menu.lua", "font_size = 44", "font_size = 45");
    EXPECT_EQ(count(), open) << "another menu";
    EXPECT_EQ(spec("play").place.font_size, 45.0F);
    replace("game/languages/en.lua", "\"Play\"", "\"Play!\"");
    EXPECT_EQ(test_->text("play"), "Play!");
    EXPECT_TRUE(test_->has("audio.volume.music"));
    EXPECT_EQ(messages(), "");
}

TEST_F(UIReloadTest, ColorsAndTheFontOfTheThemeAreReadAgain) {
    screen("return ui.component(function() return { name = \"x\", at = \"center\", text = \"will\", color = \"red500\" } end)");
    const f32 width = test_->rect("x").size().x;
    write("mle/colors.patch.lua", "require(\"mle/colors\").red500 = Color(\"#010203\")");
    reload();
    EXPECT_EQ(spec("x").look.color, 0xFF030201U);
    write("mle/ui/theme.patch.lua", "require(\"mle/ui/theme\").font = \"mle/fonts/Inter-Bold.ttf\"");
    reload();
    EXPECT_GT(test_->rect("x").size().x, width);
    EXPECT_EQ(messages(), "");
}

TEST_F(UIReloadTest, PicturesAndFontsAreMeasuredAgain) {
    start();
    write("icons/x.png", png(20, 10));
    write("fonts/x.ttf", World::text("mle/fonts/Inter-Regular.ttf"));
    screen(R"(return ui.component(function() return {
	at = "center", { name = "picture", image = "icons/x.png" }, { name = "text", text = "will", font = "fonts/x.ttf" },
} end)
)");
    const f32 text = test_->rect("text").size().x;
    EXPECT_EQ(test_->rect("picture").size(), (vec2f{20, 10}));
    write("icons/x.png", png(40, 10));
    reload();
    EXPECT_EQ(test_->rect("picture").size(), (vec2f{40, 10}));
    write("fonts/x.ttf", World::text("mle/fonts/Inter-Bold.ttf"));
    reload();
    EXPECT_GT(test_->rect("text").size().x, text);
    EXPECT_EQ(messages(), "");
}

TEST_F(UIReloadTest, AFileWithAMistakeKeepsTheLastGoodScreen) {
    openMenu();
    test_->click("settings");
    const usize open = count();
    replace("game/ui/main_menu.lua", "return ui.component(", "return ui.component((");
    EXPECT_EQ(count(), open);
    EXPECT_EQ(test_->text("play"), "Play");
    EXPECT_TRUE(messages().starts_with("ui/main_menu.lua:")) << messages();
    replace("game/ui/main_menu.lua", "return ui.component((", "return ui.component(");
    EXPECT_EQ(count(), open);
    EXPECT_EQ(messages(), "") << "it is gone together with the mistake";
}

TEST_F(UIReloadTest, NewNamesInOptionsAndStateHaveTheirFirstValues) {
    screen(R"(return ui.component({ a = 1 }, function(o)
	local self = ui.state{ count = 0 }
	return { name = "x", text = o.a + self.count, on_click = function() self.count = self.count + 1 end }
end)
)");
    test_->click("x");
    EXPECT_EQ(test_->text("x"), "2");
    write("test/page.lua", R"(return ui.component({ a = 1, b = 10 }, function(o)
	local self = ui.state{ count = 5, more = 100 }
	return { name = "x", text = o.a + o.b + self.count + self.more }
end)
)");
    reload();
    EXPECT_EQ(test_->text("x"), "112") << "count is still 1";
    EXPECT_EQ(messages(), "");
}

TEST_F(UIReloadTest, AScreenThatWasOpenedWithOptionsGetsNewDefaultsToo) {
    write("test/shop.lua", "return ui.component({ name_of = \"Shop\", gold = 0 }, function(o) return { name = \"shop\", text = o.name_of .. o.gold } end)");
    start();
    run("ui.open(\"test/shop\", { gold = 5 })");
    EXPECT_EQ(test_->text("shop"), "Shop5");
    write("test/shop.lua", "return ui.component({ name_of = \"Market\", gold = 0 }, function(o) return { name = \"shop\", text = o.name_of .. o.gold } end)");
    reload();
    EXPECT_EQ(test_->text("shop"), "Market5");
}

TEST_F(UIReloadTest, ModsAddAndChangeWhatTheyWant) {
    installMod("bob_arena");
    installMod("ana_gold");
    openMenu();
    EXPECT_EQ(countOf("arena"), 1);
    EXPECT_EQ(test_->text("arena"), "Arena");
    test_->click("arena");
    EXPECT_EQ(test_->text("back"), "Back");
    EXPECT_EQ(spec("back").look.radius, 0.0F) << "the button of the other mod";
    test_->open("ui/game/character_frame");
    EXPECT_EQ(test_->text("kills"), "1204 kills");
    EXPECT_EQ(spec("health").look.border_color, spec("shield").look.border_color);
    EXPECT_NE(eval("tostring(require('mle/colors').slate700)"), eval("tostring(Color(require('mle/tailwind_colors').slate700))"));

    for (const auto* file : {"game/ui/main_menu.lua", "user/mods/bob_arena/ui/main_menu.patch.lua", "user/mods/ana_gold/mle/ui/theme.patch.lua",
                             "user/mods/ana_gold/mle/colors.patch.lua", "game/ui/main_menu.lua"}) {
        addTo(file, "\n-- changed\n");
        EXPECT_EQ(countOf("arena"), 1) << "after a change of " << file;
    }
    EXPECT_EQ(messages(), "");
    test_->click("back");
    EXPECT_FALSE(test_->has("back")) << "on_click = ui.close";
    EXPECT_EQ(eval("getmetatable(require('mle/ui/button')).id .. ' ' .. getmetatable(require('ui/main_menu')).id"), "\"mle/ui/button ui/main_menu\"");
}

TEST_F(UIReloadTest, APatchWithAMistakeDoesNotCountAtAll) {
    installMod("bob_arena");
    openMenu();
    test_->click("settings");
    const usize open = count();
    const std::string file = "user/mods/bob_arena/ui/main_menu.patch.lua";
    const auto good = contentOf(file);
    addTo(file, "\nlocal x = nothing.there\n");
    EXPECT_EQ(countOf("arena"), 0);
    EXPECT_EQ(count(), open - 1) << "and the settings stay open";
    EXPECT_TRUE(messages().starts_with("mods/bob_arena/ui/main_menu.patch.lua:")) << messages();
    world_.write(file, good);
    reload();
    EXPECT_EQ(countOf("arena"), 1);
    EXPECT_EQ(messages(), "");
}

TEST_F(UIReloadTest, MistakesOfPatchesAreTold) {
    world_.mod("bad", "ui/main_menu.patch.lua", R"(local main_menu = require("ui/main_menu")
ui.patch(main_menu, "quit", function(quit) quit.text = "Leave" quit.text = quit.nothing.there end)
ui.patch(main_menu, "plaay", function(play) play.text = "x" end)
ui.patch(main_menu, "play", function(play) play.text = "Go" end)
)");
    openMenu();
    EXPECT_EQ(test_->text("play"), "Go") << "the others count";
    EXPECT_EQ(test_->text("quit"), "Quit") << "nothing is left of the one that fails";
    EXPECT_EQ(takeMessages(), "mods/bad/ui/main_menu.patch.lua:2: ui/main_menu: attempt to index field 'nothing' (a nil value)\n");
    test_->screens_.clear();
    EXPECT_EQ(takeMessages(), "mods/bad/ui/main_menu.patch.lua:3: ui/main_menu: a patch wants to change \"plaay\", but nothing was ever called that\n");
    eval("ui.patch(require('ui/main_menu'), function() end) return 0");
    EXPECT_EQ(takeMessages(), "console:1: ui.patch only works in a file like ui/main_menu.patch.lua, while it is loaded\n");
    eval("ui.patch(5) return 0");
    EXPECT_EQ(takeMessages(), "console:1: ui.patch needs a component, the name of an element in it, and a function\n");
}

TEST_F(UIReloadTest, AModWithItsOwnButton) {
    world_.write("user/mods/carl_ui/carl.png", png(10, 10));
    world_.mod("carl_ui", "mle/ui/button.lua", "return ui.component(function() return { name = \"carl\", image = \"carl.png\" } end)");
    openMenu();
    test_->click("settings");
    EXPECT_EQ(countOf("carl"), 0) << "it is not used, because it has no `selected`";
    EXPECT_TRUE(takeMessages().starts_with("mods/carl_ui/mle/ui/button.lua needs everything that mle/ui/button.lua has, but it has no selected."));
    world_.mod(
        "carl_ui", "mle/ui/button.lua",
        "return ui.component({ selected = false }, function(o) return { name = \"carl\", image = \"carl.png\", background = o.selected and \"red500\" } end)");
    reload();
    EXPECT_GE(countOf("carl"), 4) << "tabs are buttons too";
    EXPECT_EQ(eval("getmetatable(require('mle/ui/button')).id"), "\"mle/ui/button\"") << "it takes the place of the other one";
    EXPECT_EQ(messages(), "");
}

TEST_F(UIReloadTest, ATableThatIsReturnedAgainIsPatchedOnce) {
    write("test/page.lua", "local row = { name = \"row\", gap = 1 }\nreturn ui.component(function() row.border = live.n return { row } end)");
    world_.mod("bad", "test/page.patch.lua", "ui.patch(require(\"test/page\"), \"row\", function(e) e.gap = e.gap + 1 end)");
    start();
    eval("live.n = 1");
    test_->open("test/page");
    run("live.n = 2");
    EXPECT_EQ(spec("row").look.border, 2.0F);
    EXPECT_EQ(spec("row").place.gap, 2.0F);
    EXPECT_EQ(messages(), "");
}

TEST_F(UIReloadTest, APatchNeverAddsUp) {
    write("test/page.lua",
          "local bar = require(\"ui/bar\")\nreturn ui.component(function() return { bar{ name = \"one\", value = 1, max = 2, color = \"red500\" } } end)");
    world_.mod("carl_ui", "ui/bar.patch.lua", "require(\"ui/bar\").before = \"HP \"");
    world_.mod("carl_ui", "test/page.patch.lua", "ui.patch(require(\"ui/bar\"), function(e) e.gap = (e.gap or 0) + 1 e.name = e[2][1].text end)");
    startGame();
    test_->open("test/page");
    EXPECT_TRUE(test_->has("HP 1")) << "the patch of another file sees the default that is patched too";
    for (const auto* file : {"game/test/page.lua", "game/ui/bar.lua", "user/mods/carl_ui/test/page.patch.lua", "user/mods/carl_ui/ui/bar.patch.lua"}) {
        addTo(file, "\n-- changed\n");
        EXPECT_EQ(spec("one").place.gap, 1.0F) << "after a change of " << file;
    }
    EXPECT_EQ(messages(), "");
}
