#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "ActionsTest.h"
#include "mle/utils/File.h"

namespace {
class RebindingTest : public ActionsTest {
  protected:
    static constexpr std::string_view FILE = R"(return {
        game = {
            move = { axis2 = "w a s d, pad:lstick" },
            dash = "space, pad:a",
            save = "ctrl+s",
            look = "pad:lstick_up",
            open = "e, pad:x",
        },
        menu = { confirm = "space" },
        engine = { performance = "f3" },
    })";

    void SetUp() override {
        ActionsTest::SetUp();
        load(FILE);
        game_ = Input::i().pushContext("game");
        Console::i().loadSettings(settings_);
    }

    /// Ends and starts the engine. The settings are saved when everything else is gone.
    void restart(std::string_view file) {
        game_.reset();
        input_.reset();
        ASSERT_EQ(Console::i().saveSettings(), Result::OK);
        Console::i().reset();
        Console::i().loadSettings(settings_);
        input_.emplace();
        Input::i().setLua(&lua_);
        load(file);
        game_ = Input::i().pushContext("game");
    }
    [[nodiscard]] std::string settings() const { return std::filesystem::exists(settings_) ? readFileString(settings_).value() : ""; }

    static void rebind(std::string_view action, usize slot, std::string_view binding) {
        EXPECT_EQ(Input::i().rebind(action, slot, binding), Result::OK) << action << ": " << binding;
    }

    /// "+-" when a tap on this key is one of the action.
    static std::string tryOut(std::string_view source, std::string_view action, KeyModFlags mods = {}) {
        update();
        tap(source, mods);
        update();
        return of(action);
    }

    /// Waits for a press. The answers are here.
    void capture() {
        Input::i().capture([this](const std::optional<std::string>& binding) { captured_ += binding.value_or("nothing") + ";"; });
    }
    std::string takeCaptured() { return std::exchange(captured_, {}); }

    ContextHnd game_;
    Path settings_ = dir_ / "settings.cfg";
    std::string captured_;
};

using Names = std::vector<std::string>;
}  // namespace

TEST_F(RebindingTest, AKeyIsASetting) {
    EXPECT_EQ(Console::i().run("input.game.dash enter, pad:b"), Result::OK);
    EXPECT_EQ(tryOut("enter", "game.dash"), "+-");
    EXPECT_EQ(tryOut("space", "game.dash"), "");
    restart(FILE);
    EXPECT_EQ(settings(), "# Settings. Changed by the game, or by hand while it is not running.\ninput.game.dash = enter, pad:b\n");
    EXPECT_EQ(tryOut("enter", "game.dash"), "+-");
    EXPECT_EQ(tryOut("space", "game.dash"), "");
}

TEST_F(RebindingTest, ANewDefaultReachesEverybodyWhoHasNotChangedTheKey) {
    rebind("game.open", 0, "o");
    restart(R"(return { game = { dash = "tab", open = "tab", save = "ctrl+s" } })");
    EXPECT_EQ(tryOut("tab", "game.dash"), "+-");
    EXPECT_EQ(tryOut("tab", "game.open"), "");
    EXPECT_EQ(tryOut("o", "game.open"), "+-");
    EXPECT_EQ(settings().find("game.dash"), std::string::npos) << settings();
}

TEST_F(RebindingTest, AKeyStaysWhenItIsTheDefaultOfAnEarlierFile) {
    constexpr std::string_view ENGINE = R"(return { engine = { terminal = "ctrl+m" } })";
    constexpr std::string_view GAME = R"(return { engine = { terminal = "f1" } })";
    load(ENGINE);
    load(GAME);
    rebind("engine.terminal", 0, "ctrl+m");
    for (int start = 0; start < 2; ++start) {
        restart(ENGINE);
        load(GAME);
        EXPECT_EQ(Input::i().bindings("engine.terminal"), Names{"ctrl+m"});
    }
}

TEST_F(RebindingTest, AWrongTextIsRefused) {
    for (const auto* const text : {"spcae", "ctrl", "w a s d", ",", "a+b", "wheel"}) {
        EXPECT_EQ(Console::i().run(fmt::format("input.game.dash {}", text)), Result::INVALID_ARGUMENT) << text;
    }
    EXPECT_EQ(Console::i().run("input.game.move w a s"), Result::INVALID_ARGUMENT);
    EXPECT_EQ(Input::i().rebind("game.dash", 0, "a, b"), Result::INVALID_ARGUMENT);
    EXPECT_EQ(Input::i().rebind("game.dash", 8, "a"), Result::INVALID_ARGUMENT);
    EXPECT_EQ(Input::i().rebind("game.dsah", 0, "a"), Result::NOT_FOUND);
    EXPECT_EQ(Input::i().reset("game.dsah"), Result::NOT_FOUND);
    EXPECT_EQ(tryOut("space", "game.dash"), "+-");
    EXPECT_EQ(settings(), "");

    restart(FILE);
    ASSERT_EQ(writeFileAtomic(settings_, "input.game.dash = spcae\ninput.game.open = o\n"), Result::OK);
    Console::i().loadSettings(settings_);
    EXPECT_EQ(tryOut("space", "game.dash"), "+-");
    EXPECT_EQ(tryOut("o", "game.open"), "+-");
}

TEST_F(RebindingTest, TheCommandLineIsForThisRunOnly) {
    input_.reset();
    std::array args = {const_cast<char*>("game"), const_cast<char*>("--input.game.dash=tab")};
    Console::i().parseArgs(as<int>(args.size()), args.data());
    input_.emplace();
    Input::i().setLua(&lua_);
    load(FILE);
    game_ = Input::i().pushContext("game");
    EXPECT_EQ(tryOut("tab", "game.dash"), "+-");
    restart(FILE);
    EXPECT_EQ(settings(), "");
    EXPECT_EQ(tryOut("space", "game.dash"), "+-");
}

TEST_F(RebindingTest, EachSlotHasOneBinding) {
    rebind("game.dash", 1, "ctrl+x");
    EXPECT_EQ(tryOut("x", "game.dash", KeyModFlagBits::CTRL), "+-");
    EXPECT_EQ(tryOut("space", "game.dash"), "+-");
    EXPECT_EQ(tryOut("pad:a", "game.dash"), "");

    rebind("game.dash", 3, "wheel_up");
    EXPECT_EQ(Input::i().labels("game.dash"), (Names{"Space", "Ctrl+X", "", "Wheel Up"}));
    rebind("game.dash", 0, "none");
    EXPECT_EQ(tryOut("space", "game.dash"), "");
    EXPECT_EQ(Input::i().labels("game.dash"), (Names{"", "Ctrl+X", "", "Wheel Up"}));
    rebind("game.dash", 3, "none");
    EXPECT_EQ(Input::i().labels("game.dash"), (Names{"", "Ctrl+X"}));

    EXPECT_EQ(Input::i().reset("game.dash"), Result::OK);
    EXPECT_EQ(Input::i().labels("game.dash"), (Names{"Space", "A"}));
}

TEST_F(RebindingTest, WithoutASlotItReplacesTheOneOfTheSameDevice) {
    EXPECT_EQ(Input::i().rebind("game.dash", "pad:b"), Result::OK);
    EXPECT_EQ(Input::i().bindings("game.dash"), (Names{"space", "pad:b"}));
    EXPECT_EQ(Input::i().rebind("game.dash", "mouse_4"), Result::OK);
    EXPECT_EQ(Input::i().bindings("game.dash"), (Names{"mouse_4", "pad:b"})) << "keyboard and mouse are one device";
    EXPECT_EQ(Input::i().rebind("game.save", "pad:y"), Result::OK);
    EXPECT_EQ(Input::i().bindings("game.save"), (Names{"ctrl+s", "pad:y"})) << "it had none for the gamepad";
    rebind("game.save", 0, "none");
    EXPECT_EQ(Input::i().rebind("game.save", "f5"), Result::OK);
    EXPECT_EQ(Input::i().bindings("game.save"), (Names{"f5", "pad:y"})) << "an empty slot comes before a new one";
    EXPECT_EQ(Input::i().rebind("game.save", "f5, f6"), Result::INVALID_ARGUMENT);
    EXPECT_EQ(Input::i().rebind("game.svae", "f5"), Result::NOT_FOUND);
}

TEST_F(RebindingTest, AHeldKeyIsReleasedWhenItIsChanged) {
    press("space");
    press("w");
    update();
    rebind("game.dash", 0, "space");
    rebind("game.move", 0, "up left down right");
    EXPECT_EQ(of("game.dash"), "");
    update();
    EXPECT_EQ(of("game.dash"), "-");
    EXPECT_EQ(axis("game.move"), vec2f{});
    EXPECT_EQ(Input::i().reset("game.move"), Result::OK);
    update();
    EXPECT_EQ(of("game.dash"), "");
    EXPECT_EQ(axis("game.move"), (vec2f{0.0F, 1.0F}));
}

TEST_F(RebindingTest, AConflictIsTheSameBindingInTheSameContext) {
    EXPECT_EQ(Input::i().conflicts("game.dash"), Names{});  // The menu has the space bar too, but another context.
    rebind("game.open", 0, "space");
    EXPECT_EQ(Input::i().conflicts("game.dash"), Names{"game.open"});
    EXPECT_EQ(Input::i().conflicts("game.open"), Names{"game.dash"});
    EXPECT_EQ(Input::i().conflicts("game.save"), Names{});  // Ctrl+S is not S.
    rebind("game.save", 0, "s");
    EXPECT_EQ(Input::i().conflicts("game.save"), Names{"game.move"});
    EXPECT_EQ(Input::i().conflicts("game.look"), Names{"game.move"});  // A part of the stick
    rebind("game.open", 0, "none");
    rebind("game.dash", 0, "none");
    EXPECT_EQ(Input::i().conflicts("game.dash"), Names{});  // Two empty slots are no conflict.
}

TEST_F(RebindingTest, KeysOfTheEngineAreAConflictForEverybody) {
    rebind("game.dash", 0, "f3");
    EXPECT_EQ(Input::i().conflicts("game.dash"), Names{"engine.performance"}) << "the game never gets this key";
}

TEST_F(RebindingTest, LabelsAreForTheDeviceThatWasUsedLast) {
    EXPECT_FALSE(Input::i().usesGamepad());
    EXPECT_EQ(Input::i().label("game.dash"), "Space");
    EXPECT_EQ(Input::i().label("game.look"), "Left Stick Up");  // It has nothing else.
    tap("pad:b");
    update();
    EXPECT_TRUE(Input::i().usesGamepad());
    EXPECT_EQ(Input::i().label("game.dash"), "A");
    EXPECT_EQ(Input::i().label("game.save"), "Ctrl+S");
    Input::i().changeLabels(SDL_GAMEPAD_TYPE_PS5);
    EXPECT_EQ(Input::i().label("game.dash"), "Cross");
    rebind("game.dash", 0, "none");
    rebind("game.dash", 1, "none");
    EXPECT_EQ(Input::i().label("game.dash"), "");
}

TEST_F(RebindingTest, AScreenKnowsWhenItsLabelsAreOld) {
    u32 before = Input::i().labelsVersion();
    const auto changed = [&before] { return std::exchange(before, Input::i().labelsVersion()) != before; };
    tap("space");
    update();
    EXPECT_FALSE(changed());
    axis("pad:lstick", {0.3F, 0.0F});  // It only rests a little to the side.
    update();
    EXPECT_FALSE(changed());
    axis("pad:lstick", {1.0F, 0.0F});
    update();
    EXPECT_TRUE(changed());
    tap("pad:a");
    update();
    EXPECT_FALSE(changed());
    tap("mouse_left");
    update();
    EXPECT_TRUE(changed());
    rebind("game.dash", 0, "tab");
    EXPECT_TRUE(changed());
    Input::i().changeLabels(SDL_GAMEPAD_TYPE_PS5);
    EXPECT_TRUE(changed());
    load(FILE);
    EXPECT_TRUE(changed());
}

TEST_F(RebindingTest, AMouseOnAShakingTableIsNotUsed) {
    const auto move = [](f32 x) { Input::i().push({.type = EventType::CURSOR, .inside = true, .value = {x, 0.0F}}); };
    tap("pad:a");
    update();
    move(3.0F);
    move(-3.0F);
    update();
    move(5.0F);
    update();
    EXPECT_TRUE(Input::i().usesGamepad());
    move(5.0F);
    update();
    EXPECT_FALSE(Input::i().usesGamepad());
}

TEST_F(RebindingTest, TheNextPressIsCaptured) {
    capture();
    update();
    EXPECT_EQ(takeCaptured(), "");
    press("space");
    press("e");
    update();
    EXPECT_EQ(takeCaptured(), "space;");
    EXPECT_EQ(of("game.dash"), "");  // Nobody else gets it, until it is pressed again.
    EXPECT_EQ(of("game.open"), "+=");
    release("space");
    tap("space");
    update();
    EXPECT_EQ(takeCaptured(), "");
    EXPECT_EQ(of("game.dash"), "+-");

    for (const auto* const source : {"mouse_right", "pad:a", "wheel_up", "f3", "system_key:200"}) {
        capture();
        if (std::string_view{source} == "wheel_up") {
            axis("wheel", {1.0F, 0.0F});
        } else {
            tap(source);
        }
        update();
        EXPECT_EQ(takeCaptured(), fmt::format("{};", source));
    }
    capture();
    axis("pad:rstick", {-0.9F, 0.0F});
    axis("pad:rt", {0.9F, 0.0F});
    update();
    EXPECT_EQ(takeCaptured(), "pad:rstick_left;");
}

TEST_F(RebindingTest, AModifierIsCapturedWithItsKeyOrAlone) {
    capture();
    press("left_ctrl", KeyModFlagBits::CTRL);
    update();
    EXPECT_EQ(takeCaptured(), "");
    press("s", KeyModFlagBits::CTRL);
    update();
    EXPECT_EQ(takeCaptured(), "ctrl+s;");
    release("s", KeyModFlagBits::CTRL);
    release("left_ctrl");
    update();
    EXPECT_EQ(takeCaptured(), "");
    EXPECT_EQ(of("game.save"), "");

    capture();
    tap("right_shift");
    update();
    EXPECT_EQ(takeCaptured(), "");  // Another window can still get the focus.
    update(0.3F);
    EXPECT_EQ(takeCaptured(), "right_shift;");

    // Who holds it until the end means it too.
    capture();
    update(3.0F);
    press("left_ctrl", KeyModFlagBits::CTRL);
    update(4.9F);
    EXPECT_EQ(takeCaptured(), "");
    update(0.2F);
    EXPECT_EQ(takeCaptured(), "left_ctrl;");
    release("left_ctrl");
    update();

    // It was already down, so letting go of it is no answer.
    press("left_alt", KeyModFlagBits::ALT);
    update();
    capture();
    release("left_alt");
    update();
    EXPECT_EQ(takeCaptured(), "");

    tap("tab");
    update();
    EXPECT_EQ(takeCaptured(), "tab;");
}

TEST_F(RebindingTest, AltTabIsNoAnswer) {
    for (const int updates : {0, 1, 5}) {  // Between the key and the focus
        capture();
        press("left_alt", KeyModFlagBits::ALT);
        update();
        release("left_alt");
        for (int i = 0; i < updates; ++i) {
            update();
        }
        loseFocus();
        update();
        EXPECT_EQ(takeCaptured(), "nothing;") << updates;
    }
    capture();
    press("left_alt", KeyModFlagBits::ALT);
    loseFocus();
    update();
    EXPECT_EQ(takeCaptured(), "nothing;");
}

TEST_F(RebindingTest, AScreenAlwaysHearsThatTheWaitingIsOver) {
    capture();
    tap("escape");
    tap("space");
    update();
    EXPECT_EQ(takeCaptured(), "nothing;");
    EXPECT_EQ(of("game.dash"), "+-");

    capture();
    capture();
    EXPECT_EQ(takeCaptured(), "nothing;");
    tap("space");
    update();
    EXPECT_EQ(takeCaptured(), "space;");

    capture();
    Input::i().capture(nullptr);
    EXPECT_EQ(takeCaptured(), "nothing;");
    tap("space");
    update();
    EXPECT_EQ(takeCaptured(), "");
    EXPECT_EQ(of("game.dash"), "+-");

    // Who has only a gamepad has no Escape.
    capture();
    for (int i = 0; i < 4; ++i) {
        update(1.0F);
    }
    EXPECT_EQ(takeCaptured(), "");
    update(1.0F);
    update(1.0F);
    EXPECT_EQ(takeCaptured(), "nothing;");
}

TEST_F(RebindingTest, ACaptureCanBeginTheNextOne) {
    Input::i().capture([this](const std::optional<std::string>& first) {
        captured_ += *first + ";";
        capture();
    });
    tap("w");
    tap("a");
    tap("space");
    update();
    EXPECT_EQ(takeCaptured(), "w;a;");
    EXPECT_EQ(of("game.dash"), "+-");
}
