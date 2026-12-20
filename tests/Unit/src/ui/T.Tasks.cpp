#include <gtest/gtest.h>
#include <spdlog/fmt/fmt.h>

#include <algorithm>
#include <array>
#include <filesystem>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "UITest.h"
#include "mle/lua/TableWriter.h"
#include "mle/math/Types.h"
#include "mle/ui/Tree.h"
#include "mle/ui/UI.h"
#include "mle/utils/Types.h"

namespace {
class TasksTest : public GameUITest {
  protected:
    /// Everything that is written in an element, like "87 / 120"
    static std::string textsIn(std::string_view name) {
        std::string all;
        addTexts(TestUI::find(name), all);
        return all;
    }

    /// Everything that is known of the elements, also which ones they are. Without the tooltip of what is chosen
    static std::vector<std::pair<u32, ui::Spec>> elements() {
        const auto& tree = UI::i().tree_;
        const u32 tooltip = UI::i().tooltip_->element().node;
        std::vector<std::pair<u32, ui::Spec>> all;
        for (u32 n = 1; n < tree.size(); ++n) {
            if (tree[n].birth != 0 && !tree.isInside(n, tooltip)) {
                all.emplace_back(tree[n].birth, tree[n].spec);
            }
        }
        std::ranges::sort(all, {}, &std::pair<u32, ui::Spec>::first);
        return all;
    }

  private:
    static void addTexts(u32 n, std::string& all) {
        const auto& tree = UI::i().tree_;
        std::u32string text;
        for (const auto& letter : tree[n].spec.letters) {
            text += letter.kind == ui::Letter::Kind::LETTER ? std::u32string{letter.code} : U"";
        }
        all += text.empty() ? "" : (all.empty() ? "" : " ") + toUtf8(text);
        for (u32 child = tree[n].first; child != ui::NONE; child = tree[child].next) {
            addTexts(child, all);
        }
    }
};

/// A test of one screen as a game writes it
class SkillChoiceTest : public GameUITest {
  protected:
    int selected_ = 0;

    void open(usize count) {
        test_->function("select_skill", [this](int i) { selected_ = i; });
        UI::i().set("choice", std::vector<int>(count), [](lua::TableWriter& w, int /*i*/) {
            w.put("name", "Fireball");
            w.put("description", "Throws a ball of fire at the nearest enemy.");
            w.put("icon", "icons/skills/fireball.png");
        });
        test_->open("ui/game/skill_choice");
    }
};

struct Screen {
    const char* module;
    const char* data;  // Files of the folder data
    usize elements;
};
constexpr auto SCREENS = std::to_array<Screen>({
    {.module = "ui/main_menu", .data = "", .elements = 12},
    {.module = "ui/game/hud", .data = "hud", .elements = 58},
    {.module = "ui/game/skill_choice", .data = "choice", .elements = 13},
    {.module = "test/dialogue", .data = "", .elements = 4},
    {.module = "test/character", .data = "character", .elements = 3},
    {.module = "test/relics", .data = "relics", .elements = 81},
    {.module = "test/tree", .data = "tree", .elements = 983},
    {.module = "test/collection", .data = "collection", .elements = 1506},
});
}  // namespace

TEST_F(TasksTest, TheCharacterFrame) {
    startGame();
    const auto set = [](int health, int hits) {
        UI::i().set("health", [&](lua::TableWriter& w) {
            w.put("value", health);
            w.put("max", 120);
            w.put("overheal", 12);
            w.put("regen", 2.5F);
            w.put("hits", hits);
        });
    };
    set(87, 3);
    UI::i().set("shield", [](lua::TableWriter& w) {
        w.put("value", 40);
        w.put("max", 50);
        w.put("wait", 2);
        w.put("regen", 1.2F);
    });
    UI::i().set("xp", [](lua::TableWriter& w) {
        w.put("value", 340);
        w.put("max", 900);
        w.put("level", 7);
    });
    test_->open("ui/game/character_frame");
    EXPECT_EQ(messages(), "");
    EXPECT_EQ(test_->misfits(), std::vector<std::string>{});
    EXPECT_EQ(UI::i().tree_.count(), 24U);
    EXPECT_EQ(places("character health shield xp"), "character 0 0 460 112, health 118 6 342 34, shield 118 44 342 34, xp 118 82 342 24");
    EXPECT_EQ(textsIn("character"), "+12 87 / 120 2.5/s 40 / 50 2s 340 / 900 Lv 7");

    set(60, 4);
    test_->wait(0.01F);
    EXPECT_EQ(textsIn("health"), "+12 60 / 120 2.5/s");
    const auto& filled = UI::i().tree_[UI::i().tree_[TestUI::find("health")].first];
    EXPECT_EQ(filled.spec.look.filled, 0.5F);
}

TEST_F(TasksTest, EveryScreenWithItsData) {
    for (const auto& [module, data_name, count] : SCREENS) {
        SCOPED_TRACE(module);
        startGame();
        data(data_name);
        test_->open(module);
        EXPECT_EQ(messages(), "");
        EXPECT_EQ(elements().size(), count);
        EXPECT_EQ(test_->misfits(), std::vector<std::string>{});
        EXPECT_EQ(test_->misfitsEverywhere(), std::vector<std::string>{});
        EXPECT_EQ(messages(), "");
    }
}

TEST_F(TasksTest, EveryPageOfTheSettingsAndEveryQuestion) {
    installMod("bob_arena");
    write("test/question.lua",
          "return ui.component(function() return require(\"mle/ui/question\"){ text = tr(\"settings.keep_size\", { seconds = 12 }), on_yes = ui.close, on_no = "
          "ui.close } end)");
    startGame();
    data("hud");
    test_->open("ui/main_menu");
    EXPECT_EQ(test_->misfitsEverywhere(), std::vector<std::string>{});
    test_->click("settings");
    for (const auto* page : {"video", "audio", "controls"}) {
        SCOPED_TRACE(page);
        test_->click(page);
        EXPECT_EQ(test_->misfitsEverywhere(), std::vector<std::string>{});
    }
    test_->click("video");
    test_->click("window.size");
    EXPECT_TRUE(test_->has("choices"));
    EXPECT_EQ(test_->misfitsEverywhere(), std::vector<std::string>{});
    test_->open("test/question");
    EXPECT_TRUE(test_->has("question"));
    EXPECT_EQ(test_->misfitsEverywhere(), std::vector<std::string>{});
    EXPECT_EQ(messages(), "");
}

TEST_F(TasksTest, TheTestForEveryLanguageFindsWhatIsTooSmall) {
    write("languages/de.lua", "Data.de[\"menu.play\"] = \"Weiterspielen\"");
    write("test/page.lua",
          "return ui.component(function() return { modal = true, name = \"x\", width = 90, height = 40, font_size = 30, max_lines = 1, text = "
          "tr(\"menu.play\") } end)");
    startGame();
    test_->open("test/page");
    EXPECT_EQ(test_->misfits(), std::vector<std::string>{});
    const auto all = test_->misfitsEverywhere();
    ASSERT_FALSE(all.empty());
    EXPECT_EQ(all.front(), "1280 x 720, scale 0.7, de: test/page > x \"Weiterspielen\" is cut");
    EXPECT_TRUE(all.back().contains("long: test/page > x")) << all.back();
    EXPECT_EQ(test_->text("x"), "Play") << "everything is as before";
    EXPECT_EQ(UI::i().screen(), (vec2f{1920, 1080}));
}

TEST_F(TasksTest, NothingIsDifferentAfterAReload) {
    for (const auto& [module, data_name, _] : SCREENS) {
        SCOPED_TRACE(module);
        startGame();
        data(data_name);
        test_->open(module);
        const auto before = elements();
        write("mle/ui/theme.patch.lua", "-- changed");
        EXPECT_TRUE(std::ranges::contains(reload(), "mle/ui/theme.lua"));
        EXPECT_TRUE(elements() == before);
        EXPECT_EQ(messages(), "");
        std::filesystem::remove(world_.dir / "game/mle/ui/theme.patch.lua");
    }
}

TEST_F(SkillChoiceTest, AClickSelectsTheSecondOne) {
    startGame();
    open(3);
    EXPECT_EQ(test_->text("option 2/name"), "Fireball");
    test_->click("option 2");
    EXPECT_EQ(selected_, 2);
}

TEST_F(SkillChoiceTest, OneToFiveFitIntoEveryWindow) {
    startGame();
    for (const vec2i window : {vec2i{1920, 1080}, vec2i{1280, 720}, vec2i{3440, 1440}}) {
        test_->resize(window);
        for (usize count = 1; count <= 5; ++count) {
            SCOPED_TRACE(fmt::format("{} in {} x {}", count, window.x, window.y));
            open(count);
            EXPECT_EQ(test_->misfits(), std::vector<std::string>{});
            EXPECT_GT(test_->rect("option 1").size().y, 96.0F);
            EXPECT_EQ(test_->rect("option 1").size().y, test_->rect(fmt::format("option {}", count)).size().y);
        }
    }
}
