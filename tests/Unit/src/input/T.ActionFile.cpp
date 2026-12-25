#include <algorithm>
#include <string>
#include <vector>

#include "ActionsTest.h"
#include "World.h"

using input::ActionType;

namespace {
class ActionFileTest : public ActionsTest {};

/// The real mle/input.lua
class EngineActionsTest : public ::testing::Test {
  protected:
    static void SetUpTestSuite() { threads::setCurrent(ThreadRole::MAIN, "main"); }
    void SetUp() override {
        lua_.init();
        Input::i().setLua(&lua_);
        ASSERT_EQ(Input::i().load("mle/input"), Result::OK);
    }

    TempDir dir_;
    ServiceScope<Paths> paths_{Paths::CI{.user_dir = dir_.path()}};
    ServiceScope<Files> files_{layersWith(dir_ / "game")};
    Lua lua_;
    ServiceScope<Input> input_;
};

using Names = std::vector<std::string>;
}  // namespace

TEST_F(ActionFileTest, AnActionIsATextOrATable) {
    load(R"(return {
        game = {
            dash = "Space, pad:a",
            jump = { "up", repeats = true },
            zoom = { axis = "minus equals, wheel" },
            move = { axis2 = "w a s d, pad:lstick", deadzone = 0.5 },
            nothing = "none",
        },
    })");
    EXPECT_EQ(Input::i().action("game.dash").type, ActionType::BUTTON);
    EXPECT_EQ(Input::i().action("game.jump").type, ActionType::BUTTON);
    EXPECT_EQ(Input::i().action("game.zoom").type, ActionType::AXIS);
    EXPECT_EQ(Input::i().action("game.move").type, ActionType::AXIS2);

    const auto game = Input::i().pushContext("game");
    press("space");
    press("up");
    axis("pad:lstick", {0.5F, 0.0F});
    update();
    update(0.5F);
    EXPECT_EQ(of("game.dash"), "=");
    EXPECT_EQ(of("game.jump"), "++=");
    EXPECT_EQ(axis("game.move"), vec2f{});
    EXPECT_TRUE(lua_.errors().empty());
}

TEST_F(ActionFileTest, EveryMistakeHasItsLineAndHarmsNothingElse) {
    load(R"(return {
        game = {
            dash = "spcae",
            jump = { "up", repeat_it = true },
            zoom = { axis = "minus" },
            move = { axis2 = "w a s d", deadzone = 2 },
            stop = 5,
            wait = {},
            fire = "mouse_left",
            ["a b"] = "x",
        },
        menu = "enter",
        [1] = { up = "up" },
    })");
    std::string all;
    for (const auto& error : lua_.errors()) {
        all += error + "\n";
    }
    lua_.clearErrors();
    for (const auto* const expected : {
             "input_1.lua:3: game.dash: there is no key or button \"spcae\", did you mean \"space\"?\n",
             "input_1.lua:4: game.jump.repeat_it: nothing reads this key, did you mean \"repeats\"?\n",
             "input_1.lua:5: game.zoom.axis: expected two keys for minus and plus, a trigger or the wheel, got \"minus\"\n",
             "input_1.lua:6: game.move.deadzone: expected a number from 0 to 0.9, got 2\n",
             "input_1.lua:7: game.stop: expected a text, got 5\n",
             "input_1.lua:8: game.wait[1]: this key has to be there\n",
             "input_1.lua:10: game[\"a b\"]: a name has only letters, digits and _\n",
             "input_1.lua:12: menu: expected a table, got \"enter\"\n",
             "input_1.lua:13: [1]: nothing reads this key\n",
         }) {
        EXPECT_TRUE(all.contains(expected)) << expected << " is not in\n" << all;
    }

    const auto game = Input::i().pushContext("game");
    press("mouse_left");
    press("up");
    press("w");
    press("space");
    update();
    EXPECT_EQ(of("game.fire"), "+=");
    EXPECT_EQ(of("game.jump"), "+=");
    EXPECT_EQ(axis("game.move"), (vec2f{0.0F, 1.0F}));
    EXPECT_EQ(of("game.dash"), "");
    EXPECT_TRUE(lua_.errors().empty());  // It is there, only without a key.
}

TEST_F(ActionFileTest, AnAxisWithAMistakeIsStillAnAxis) {
    load(R"(return { game = { move = { axis2 = "w a s dd" }, gas = { axis = "q ee" } } })");
    lua_.clearErrors();
    EXPECT_EQ(Input::i().action("game.move").type, ActionType::AXIS2);
    EXPECT_EQ(Input::i().action("game.gas").type, ActionType::AXIS);
    // So what the player has chosen for it still fits.
    EXPECT_EQ(Input::i().rebind("game.move", 0, "up left down right"), Result::OK);
}

TEST_F(ActionFileTest, AFileThatIsMissingOrBrokenIsAnError) {
    EXPECT_NE(Input::i().load("nothing"), Result::OK);
    load("return {", Result::LUA_ERROR);
    lua_.clearErrors();
    load("return 5", Result::LUA_ERROR);
    EXPECT_TRUE(std::ranges::contains(lua_.errors(), "input_2.lua: expected a table, got 5")) << fmt::format("{}", fmt::join(lua_.errors(), "\n"));
    load("return {}", Result::LUA_ERROR);  // The others are asked for again.
    EXPECT_EQ(Input::i().actions("game"), Names{});
}

TEST_F(ActionFileTest, ALaterFileReplacesSingleActions) {
    load(R"(return { ui = { accept = "enter, pad:a", back = "escape" }, engine = { terminal = "ctrl+m" } })");
    load(R"(return { ui = { accept = "space" }, game = { dash = "enter" } })");
    const auto ui = Input::i().pushContext("ui");
    tap("space");
    tap("escape");
    tap("enter");
    update();
    EXPECT_EQ(of("ui.accept"), "+-");
    EXPECT_EQ(of("ui.back"), "+-");
    EXPECT_EQ(of("game.dash"), "");  // Not active

    // What is wrong with the new one is no reason to lose the old one.
    load(R"(return { ui = { accept = "spcae" } })");
    EXPECT_EQ(takeError(), "input_3.lua:1: ui.accept: there is no key or button \"spcae\", did you mean \"space\"?");
    tap("space");
    update();
    EXPECT_EQ(of("ui.accept"), "+-");
}

TEST_F(ActionFileTest, AScreenShowsTheActionsInTheOrderOfTheFile) {
    load(R"(return {
        ui = { up = "up", down = "down" },
        game = {
            walk = { axis2 = "w a s d" }, zoom = "z",
            attack = { "a" },
            dash = "space",
            block = "b", ammo = "r",
        },
    })");
    EXPECT_EQ(Input::i().actions("game"), (Names{"game.walk", "game.zoom", "game.attack", "game.dash", "game.block", "game.ammo"}));
    EXPECT_EQ(Input::i().actions("ui"), (Names{"ui.up", "ui.down"}));
    EXPECT_EQ(Input::i().actions("menu"), Names{});

    // Another file with new keys does not move them.
    load(R"(return { game = { ammo = "q", aim = "x", walk = { axis2 = "up left down right" } } })");
    EXPECT_EQ(Input::i().actions("game"), (Names{"game.walk", "game.zoom", "game.attack", "game.dash", "game.block", "game.ammo", "game.aim"}));
}

TEST_F(ActionFileTest, AnUnknownActionIsOneErrorAndNeverPressed) {
    load(R"(return { game = { dash = "space", crouch = "c" } })");
    const auto game = Input::i().pushContext("game");
    const auto& wrong = Input::i().action("game.dsah");
    EXPECT_EQ(takeError(), "there is no action \"game.dsah\", did you mean \"game.dash\"?");
    tap("space");
    update();
    EXPECT_FALSE(wrong.pressed());
    EXPECT_EQ(&Input::i().action("game.dsah"), &wrong);
    EXPECT_TRUE(lua_.errors().empty());
    EXPECT_EQ(Input::i().actions("game").size(), 2U);

    // It works as soon as some file has it.
    load(R"(return { game = { dsah = "tab" } })");
    tap("tab");
    update();
    EXPECT_TRUE(wrong.pressed());
}

TEST_F(ActionFileTest, AFileCanChangeWhileTheGameRuns) {
    load(R"(return { game = { dash = "space", jump = "j", crouch = "c" } })");
    const auto game = Input::i().pushContext("game");
    const auto& dash = Input::i().action("game.dash");
    const auto& fire = Input::i().action("game.fire");
    lua_.clearErrors();
    const u32 labels = Input::i().labelsVersion();
    press("space");
    press("c");
    update();
    ASSERT_TRUE(dash.down);

    const auto changed = write("input_1", R"(return { game = { dash = "enter", jump = "jj", fire = "f" } })");
    ASSERT_EQ(changed, Names{"input_1.lua"});
    lua_.reload(changed);
    Input::i().reload(Names{"weapons.lua", "input_1"});
    EXPECT_EQ(Input::i().labelsVersion(), labels);
    Input::i().reload(changed);
    EXPECT_NE(Input::i().labelsVersion(), labels);
    EXPECT_EQ(takeError(), "input_1.lua:1: game.jump: there is no key or button \"jj\"");

    EXPECT_FALSE(dash.down);
    press("enter");
    press("j");
    press("f");
    update();
    EXPECT_EQ(of("game.dash"), "+-=");  // Let go because of the new file, and pressed
    EXPECT_EQ(of("game.jump"), "+=");   // A mistake changes nothing.
    EXPECT_TRUE(fire.pressed());
    EXPECT_EQ(Input::i().actions("game"), (Names{"game.dash", "game.jump", "game.fire"}));

    // One that is gone does nothing, but who has it can keep it.
    const auto& crouch = Input::i().action("game.crouch");
    EXPECT_EQ(crouch.releases, 1U);
    release("c");
    press("c");
    update();
    EXPECT_FALSE(crouch.pressed());
}

TEST(ActionsOfMods, PatchesChangeAndAddKeys) {
    World w;
    w.write("game/input.lua", "return {\n\tgame = { walk = \"w\", dash = \"space\", jump = \"j\" },\n}");
    w.mod("bob", "input.patch.lua", "local keys = require(\"input\").game\nkeys.dash = \"enter\"\nkeys.zoom = \"x\"\nkeys.aim = \"y\"\n");
    w.mod("carl", "input.patch.lua", "require(\"input\").game.block = \"b\"\n");
    w.start();
    const ServiceScope<Input> input;
    Input::i().setLua(w.lua.get());
    EXPECT_EQ(Input::i().load("input"), Result::OK);
    EXPECT_EQ(w.errors(), "");
    EXPECT_EQ(Input::i().actions("game"), (Names{"game.walk", "game.dash", "game.jump", "game.zoom", "game.aim", "game.block"}));
    EXPECT_EQ(Input::i().labels("game.dash"), Names{"Enter"});
    EXPECT_EQ(Input::i().labels("game.jump"), Names{"J"});
}

TEST(ActionsOfMods, AFileWithAMistakeCountsAsIfItWasNotThere) {
    World w;
    w.write("game/input.lua", "return {\n\tgame = { walk = \"w\", dash = \"space\", jump = \"j\" },\n}");
    w.mod("bob", "input.patch.lua", "local keys = require(\"input\").game\nkeys.walk = \"x\"\nkeys.dash = \"spcae\"\n");
    w.mod("carl", "input.patch.lua", "require(\"input\").game.jump = \"k\"\n");
    w.start();
    const ServiceScope<Input> input;
    Input::i().setLua(w.lua.get());
    const auto labels = [] { return Names{Input::i().labels("game.walk").at(0), Input::i().labels("game.dash").at(0), Input::i().labels("game.jump").at(0)}; };
    EXPECT_EQ(Input::i().load("input"), Result::OK);
    EXPECT_EQ(w.errors(),
              "mods/bob/input.patch.lua is not used because of these mistakes\n"
              "mods/bob/input.patch.lua:3: game.dash: there is no key or button \"spcae\", did you mean \"space\"?\n");
    EXPECT_EQ(labels(), (Names{"W", "Space", "K"}));

    // The player repairs it while the game runs.
    w.mod("bob", "input.patch.lua", "local keys = require(\"input\").game\nkeys.walk = \"x\"\nkeys.dash = \"enter\"\n");
    w.update();
    Input::i().reload(w.loaded);
    EXPECT_EQ(w.errors(), "");
    EXPECT_EQ(labels(), (Names{"X", "Enter", "K"}));

    w.remove("user/mods/carl/input.patch.lua");
    w.mod("bob", "input.patch.lua", "return 5");
    w.update();
    Input::i().reload(w.loaded);
    EXPECT_EQ(w.errors(),
              "mods/bob/input.patch.lua: what it returns needs everything that was there, but it has no table. "
              "To change only a part, change require(\"input\") and return nothing\n");
}

TEST_F(EngineActionsTest, AMenuNeedsNoKeyboardAndNoMouse) {
    const auto ui = Input::i().pushContext("ui");
    const auto all = Input::i().actions("ui");
    for (const std::string name : {"up", "down", "left", "right", "accept", "back", "alt", "next_tab", "previous_tab", "scroll", "zoom"}) {
        ASSERT_TRUE(std::ranges::contains(all, "ui." + name)) << name;
        for (const bool gamepad : {false, true}) {
            Input::i().useGamepad(gamepad);
            const auto label = Input::i().label("ui." + name);
            EXPECT_TRUE(!label.empty()) << name << " " << gamepad;
        }
    }
    EXPECT_EQ(Input::i().actions("engine"), (Names{"engine.terminal", "engine.performance"}));

    // Nothing in a menu does two things.
    for (const auto& name : all) {
        EXPECT_EQ(Input::i().conflicts(name), Names{}) << name;
    }
}
