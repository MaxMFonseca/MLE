#include <gtest/gtest.h>
#include <spdlog/fmt/fmt.h>

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "UITest.h"
#include "mle/core/Files.h"
#include "mle/utils/String.h"

namespace {
/// The screens of docs/ui.md, as they stand there
class DocsTest : public UITest {
  protected:
    std::map<std::string, std::string> files_;  // Name to content
    std::optional<WindowCVars> window_cvars_;
    std::optional<OtherCVars> other_cvars_;
    std::vector<std::string> done_;  // Calls of G

    void SetUp() override {
        const auto text_r = readFileString(MLE_TEST_RES "/../../../docs/ui.md");
        ASSERT_TRUE(text_r.has_value());
        doc_ = *text_r;
        constexpr std::string_view BEGIN = "~~~lua\n-- ";
        for (usize at = doc_.find(BEGIN); at != std::string::npos; at = doc_.find(BEGIN, at + 1)) {
            const usize name = at + BEGIN.size();
            const usize code = doc_.find('\n', name) + 1;
            const std::string file = doc_.substr(name, code - 1 - name);
            EXPECT_TRUE(files_.emplace(file, doc_.substr(code, doc_.find("~~~", code) - code)).second) << file << " is there twice";
        }
        for (const auto& [file, code] : files_) {
            if (!file.ends_with(".patch.lua")) {
                write(file, code);
            }
        }
        for (const auto* picture : {"quest", "fireball", "arc"}) {
            write(fmt::format("icons/{}.png", picture), png(128, 128));
        }
        write("input.lua", "return { game = { dash = 'space, pad:a', use = 'e, pad:y', inventory = 'i' } }");
        window_cvars_.emplace();
        other_cvars_.emplace();
    }

    /// Starts the game, with this in live and with everything in G
    void startWith(const std::string& data) {
        start();
        for (const auto* name : {"leave", "select_skill", "move_skill", "set_name", "next_line", "play"}) {
            test_->function(name, [this, name](const sol::variadic_args& args) {
                std::string call = name;
                for (const auto& arg : args) {
                    call += " " + lua::toString(arg);
                }
                done_.push_back(call);
            });
        }
        run(data);
    }
    /// Opens it and looks at it in every size and language.
    void open(const std::string& module) {
        test_->open(module);
        EXPECT_EQ(test_->misfitsEverywhere(), std::vector<std::string>{});
        EXPECT_EQ(messages(), "");
    }

    std::string doc_;
};
}  // namespace

TEST_F(DocsTest, EveryBlockOfLuaIsAFileWithAName) {
    usize blocks = 0;
    for (usize at = doc_.find("~~~lua"); at != std::string::npos; at = doc_.find("~~~lua", at + 1)) {
        ++blocks;
    }
    EXPECT_EQ(files_.size(), blocks);
    for (const auto& [file, _] : files_) {
        EXPECT_TRUE(file.ends_with(".lua")) << file;
    }
}

TEST_F(DocsTest, TheFirstScreen) {
    startWith("live.gold = 7 live.map = 'the desert'");
    open("ui/gold");
    EXPECT_EQ(test_->text("gold"), "7 gold");
    test_->click("gold");
    EXPECT_EQ(test_->text("where"), "Found in the desert");
    run("live.gold = 8");
    EXPECT_EQ(test_->text("gold"), "8 gold");
}

TEST_F(DocsTest, LayoutAndComponents) {
    startWith(
        "live.quest = { title = 'The long way to the other side of the mountain', gold = 250, done = 0.4, is_new = true }"
        "live.health = { value = 87, max = 120 } live.hits = 3");
    open("ui/quest");
    EXPECT_GT(test_->rect("title").size().y, 60.0F) << "two lines";
    test_->close("ui/quest");
    open("ui/life");
    EXPECT_EQ(test_->text("health/number"), "87 / 120");
    EXPECT_EQ(test_->rect("shield").size().y, 24.0F);
}

TEST_F(DocsTest, AList) {
    startWith("live.bag = { { id = 1, name = 'Bow', details = 'Shoots far' }, { id = 2, name = 'Axe', details = 'Hits hard' } }");
    open("ui/bag");
    test_->click("2");
    EXPECT_EQ(test_->text("2/details"), "Hits hard");
    run("live.bag = { live.bag[2], live.bag[1] }");
    test_->wait(1.0F);
    EXPECT_EQ(test_->text("2/details"), "Hits hard");
    EXPECT_LT(test_->rect("2").min().y, test_->rect("1").min().y);
    run("live.bag = {}");
    test_->wait(1.0F);
    EXPECT_FALSE(test_->has("2"));
    EXPECT_TRUE(test_->has("empty"));
    test_->press("ui.back");
    EXPECT_FALSE(test_->has("empty"));
    EXPECT_EQ(messages(), "");
}

TEST_F(DocsTest, AMenuAndItsSettings) {
    startWith("");
    open("ui/pause");
    EXPECT_EQ(test_->pointed(), "go on");
    test_->click("settings");
    EXPECT_TRUE(test_->has("window.size"));
    EXPECT_EQ(test_->misfitsEverywhere(), std::vector<std::string>{});
    test_->click("controls");
    EXPECT_TRUE(test_->has("input.game.dash"));
    EXPECT_EQ(test_->misfitsEverywhere(), std::vector<std::string>{});
    test_->press("ui.back");
    EXPECT_FALSE(test_->has("input.game.dash"));
    test_->press("ui.down");
    test_->press("ui.accept");
    EXPECT_TRUE(test_->has("question"));
    test_->click("yes");
    EXPECT_EQ(done_, std::vector<std::string>{"leave"});
    test_->press("ui.back");
    test_->press("ui.back");
    EXPECT_FALSE(test_->has("go on")) << "closed";
    EXPECT_EQ(messages(), "");
}

TEST_F(DocsTest, Messages) {
    startWith("live.messages = { { id = 1, text = 'The door is open' }, { id = 2, text = 'The wolves are here', important = true } }");
    open("ui/message");
    const f32 below = test_->rect("2").min().y;
    run("live.messages = { live.messages[2] }");
    test_->wait(1.0F);
    EXPECT_FALSE(test_->has("1"));
    EXPECT_LT(test_->rect("2").min().y, below);
}

TEST_F(DocsTest, ThreeChoices) {
    startWith(
        "live.choice = { { name = 'Arc', description = 'Jumps from one enemy to the next.', icon = 'icons/arc.png' },"
        "{ name = 'Fireball', description = 'Throws a ball of fire.', icon = 'icons/fireball.png' } }");
    open("ui/skill_choice");
    EXPECT_EQ(test_->text("option 2/name"), "Fireball");
    test_->click("option 2");
    EXPECT_EQ(done_, std::vector<std::string>{"select_skill 2"});
}

TEST_F(DocsTest, DragAndDrop) {
    startWith("live.slots = { { id = 1, skill = { id = 'arc', name = 'Arc', icon = 'icons/arc.png' } }, { id = 2 }, { id = 3, locked = true } }");
    open("ui/hotbar");
    test_->drag("slot 1/skill", "slot 3");
    EXPECT_EQ(done_, std::vector<std::string>{}) << "locked";
    test_->drag("slot 1/skill", "slot 2");
    EXPECT_EQ(done_, std::vector<std::string>{"move_skill \"arc\" 2"});
    EXPECT_EQ(messages(), "");
}

TEST_F(DocsTest, ATextField) {
    startWith("");
    open("ui/player_name");
    test_->click("field");
    test_->type("Ann, the queen of all twenty letters");
    test_->press("enter");
    EXPECT_EQ(done_, std::vector<std::string>{"set_name \"Ann, the queen of al\""});
    EXPECT_EQ(messages(), "");
}

TEST_F(DocsTest, Dialogue) {
    write("languages/en.lua", files_["languages/en.lua"] + "Data.en['smith.hello'] = 'Hello. Do you need a new sword, or has the old one learned to hit?'");
    startWith("");
    run("ui.open('ui/dialogue', { text = tr('smith.hello'), on_next = G.next_line })");
    test_->press("ui.accept");
    EXPECT_EQ(done_, std::vector<std::string>{}) << "everything is there now";
    test_->press("ui.accept");
    EXPECT_EQ(done_, std::vector<std::string>{"next_line"});
    EXPECT_EQ(test_->misfitsEverywhere(), std::vector<std::string>{});
    EXPECT_EQ(messages(), "");
}

TEST_F(DocsTest, Languages) {
    startWith("cvars['ui.language'] = 'de'");
    EXPECT_EQ(eval("return tr('quest.kills', { n = 3 })"), "\"Noch 3 besiegen\"");
    EXPECT_EQ(eval("return tr('quest.items', { n = 1 })"), "\"1 item\"") << "from en";
    EXPECT_EQ(messages(), "");
}

TEST_F(DocsTest, AModChangesTheMenu) {
    world_.write("user/mods/arena/mod.txt", "id = arena\nversion = 1.0\ngame = 1.4\n");
    world_.write("user/mods/arena/ui/pause.patch.lua", files_["ui/pause.patch.lua"]);
    world_.write("user/mods/arena/ui/arena.lua", "return ui.component(function() return { name = 'arena page', modal = true, width = 90, height = 90 } end)");
    world_.write("user/mods/arena/mle/colors.patch.lua", "require(\"mle/colors\").gold = Color(\"#FFC83C\")");
    startWith("");
    open("ui/pause");
    EXPECT_EQ(test_->text("leave"), "Give up");
    EXPECT_LT(test_->rect("arena").min().y, test_->rect("leave").min().y);
    test_->click("arena");
    EXPECT_TRUE(test_->has("arena page"));
    EXPECT_EQ(messages(), "");
}

TEST_F(DocsTest, TheReadyComponents) {
    usize count = 0;
    for (const auto line : split(doc_, '\n')) {
        if (!line.starts_with("| `mle/ui/")) {
            continue;
        }
        const std::string module{line.substr(3, line.find('`', 3) - 3)};
        const std::string name = module.substr(module.rfind('/') + 1);
        SCOPED_TRACE(name);
        EXPECT_TRUE(std::filesystem::exists(Path{MLE_TEST_RES} / "../../../res" / (module + ".lua")));
        const usize use = line.find("`" + name + "{");
        if (use == std::string_view::npos) {
            continue;
        }
        ++count;
        write("test/ready.lua",
              fmt::format(
                  "local {0}, fn = require(\"{1}\"), function() end\n"
                  "return ui.component(function() local self = ui.state{{ tab = \"a\" }} return {{ modal = true, width = 600, name = \"page\", {2} }} end)",
                  name, module, line.substr(use + 1, line.find('`', use + 1) - use - 1)));
        startWith("");
        test_->open("test/ready");
        EXPECT_TRUE(test_->has("page"));
        EXPECT_GE(UI::i().tree_.count(), 2U);
        EXPECT_EQ(messages(), "");
    }
    EXPECT_EQ(count, 7U);
}
