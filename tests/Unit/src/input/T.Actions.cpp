#include <algorithm>
#include <array>
#include <string>
#include <vector>

#include "ActionsTest.h"
#include "mle/core/Allocations.h"

namespace {
class ActionRulesTest : public ActionsTest {
  protected:
    void SetUp() override {
        ActionsTest::SetUp();
        load(R"(return {
            game = {
                move = { axis2 = "w a s d, up left down right, pad:lstick", deadzone = 0.2 },
                zoom = { axis = "minus equals, wheel" },
                gas = { axis = "pad:lt pad:rt" },
                dash = "space, pad:a",
                fire = "mouse_left, pad:rt",
                jump = "wheel_up",
                save = "ctrl+s",
                save_all = "ctrl+shift+s",
                look_up = "pad:rstick_up",
            },
            hud = { use = "space", chat = "enter" },
            car = { drive = { axis2 = "w a s d" }, horn = "space" },
            menu = { up = { "w, mouse_right, pad:up", repeats = true }, confirm = "space", scroll = { axis = "s w" } },
            ui = { accept = "space" },
        })");
        game_ = Input::i().pushContext("game");
    }

    ContextHnd game_;
};

constexpr KeyModFlags CTRL = KeyModFlagBits::CTRL;
constexpr KeyModFlags SHIFT = KeyModFlagBits::SHIFT;
}  // namespace

// Rule 1

TEST_F(ActionRulesTest, ATapWithinOneUpdateIsAPressAndARelease) {
    tap("space");
    update();
    EXPECT_EQ(of("game.dash"), "+-");
    update();
    EXPECT_EQ(of("game.dash"), "");

    tap("space");
    tap("space");
    press("space");
    update();
    EXPECT_EQ(of("game.dash"), "+++--=");
    release("space");
    tap("space");
    update();
    EXPECT_EQ(of("game.dash"), "+--");
}

TEST_F(ActionRulesTest, TwoKeysOfOneActionAreOnePress) {
    press("space");
    update();
    press("pad:a");
    release("space");
    update();
    EXPECT_EQ(of("game.dash"), "=");
    release("pad:a");
    update();
    EXPECT_EQ(of("game.dash"), "-");
}

TEST_F(ActionRulesTest, AnActionKnowsForHowLongItIsHeld) {
    press("space");
    update(0.25F);
    EXPECT_EQ(Input::i().action("game.dash").held_s, 0.0F);
    update(0.25F);
    update(0.25F);
    EXPECT_EQ(Input::i().action("game.dash").held_s, 0.5F);
    release("space");
    update(0.25F);
    EXPECT_EQ(Input::i().action("game.dash").held_s, 0.5F);
    update(0.25F);
    EXPECT_EQ(Input::i().action("game.dash").held_s, 0.0F);

    press("space");
    update(0.25F);
    update(0.25F);
    release("space");
    press("space");
    update(0.25F);
    EXPECT_EQ(Input::i().action("game.dash").held_s, 0.0F);
}

// Rule 2

TEST_F(ActionRulesTest, AnAxisIsWhatIsHeld) {
    press("w");
    update();
    EXPECT_EQ(axis("game.move"), (vec2f{0.0F, 1.0F}));
    press("d");
    update();
    EXPECT_NEAR(axis("game.move").x, 0.7071F, 0.0001F);
    EXPECT_NEAR(axis("game.move").y, 0.7071F, 0.0001F);
    press("s");
    release("d");
    update();
    EXPECT_EQ(axis("game.move"), vec2f{});  // Both ways at once
    release("w");
    update();
    EXPECT_EQ(axis("game.move"), (vec2f{0.0F, -1.0F}));
    tap("a");
    release("s");
    update();
    EXPECT_EQ(axis("game.move"), vec2f{});

    press("equals");
    update();
    EXPECT_EQ(value("game.zoom"), 1.0F);
    press("minus");
    release("equals");
    update();
    EXPECT_EQ(value("game.zoom"), -1.0F);
}

TEST_F(ActionRulesTest, TheStrongestBindingOfAnAxisWins) {
    press("w");
    press("up");
    axis("pad:lstick", {0.6F, 0.0F});
    update();
    EXPECT_EQ(axis("game.move"), (vec2f{0.0F, 1.0F}));
    release("w");
    release("up");
    update();
    EXPECT_NEAR(axis("game.move").x, 0.5F, 0.0001F);  // Half of the way from the dead zone to the end
    axis("pad:lstick", {1.0F, 1.0F});
    update();
    EXPECT_NEAR(glm::length(axis("game.move")), 1.0F, 0.0001F);
}

TEST_F(ActionRulesTest, DeadZonesAreRoundAndStartWithZero) {
    axis("pad:lstick", {0.14F, 0.14F});
    update();
    EXPECT_EQ(axis("game.move"), vec2f{});
    axis("pad:lstick", {0.15F, 0.15F});
    update();
    EXPECT_GT(axis("game.move").x, 0.0F);
    EXPECT_LT(axis("game.move").x, 0.02F);
    axis("pad:lstick", {0.0F, -1.0F});
    update();
    EXPECT_EQ(axis("game.move"), (vec2f{0.0F, -1.0F}));

    axis("pad:rt", {0.6F, 0.0F});
    update();
    EXPECT_NEAR(value("game.gas"), 0.5F, 0.0001F);
    axis("pad:lt", {1.0F, 0.0F});
    update();
    EXPECT_NEAR(value("game.gas"), -0.5F, 0.0001F);
}

TEST_F(ActionRulesTest, TheWheelTellsHowFarItWasTurned) {
    axis("wheel", {1.0F, 0.0F});
    axis("wheel", {2.0F, 0.0F});
    update();
    EXPECT_EQ(value("game.zoom"), 3.0F);
    update();
    EXPECT_EQ(value("game.zoom"), 0.0F);
    axis("wheel", {-1.0F, 0.0F});
    press("equals");
    axis("wheel", {-1.0F, 0.0F});
    update();
    EXPECT_EQ(value("game.zoom"), -2.0F);
}

// Rule 3

TEST_F(ActionRulesTest, APressGoesToTheTopmostContextThatWantsIt) {
    const auto hud = Input::i().pushContext("hud");
    tap("space");
    tap("mouse_left");
    update();
    EXPECT_EQ(of("hud.use"), "+-");
    EXPECT_EQ(of("game.dash"), "");
    EXPECT_EQ(of("game.fire"), "+-");

    // The binding counts, not the action: the button A is not one of the HUD.
    tap("pad:a");
    update();
    EXPECT_EQ(of("game.dash"), "+-");
}

TEST_F(ActionRulesTest, WhoHasThePressGetsTheRelease) {
    press("space");
    update();
    const auto hud = Input::i().pushContext("hud");
    update();
    EXPECT_EQ(of("game.dash"), "=");
    release("space");
    press("space");
    update();
    EXPECT_EQ(of("game.dash"), "-");
    EXPECT_EQ(of("hud.use"), "+=");
}

TEST_F(ActionRulesTest, TheBindingWithTheMostModifiersWins) {
    tap("s", CTRL);
    update();
    EXPECT_EQ(of("game.save"), "+-");
    EXPECT_EQ(of("game.save_all"), "");
    press("s", CTRL | SHIFT);
    update();
    EXPECT_EQ(of("game.save"), "");
    EXPECT_EQ(of("game.save_all"), "+=");
    EXPECT_EQ(axis("game.move"), vec2f{});
    release("s", CTRL | SHIFT);
    update();

    // Shift+S is no binding, so it is S.
    press("s", SHIFT);
    update();
    EXPECT_EQ(axis("game.move"), (vec2f{0.0F, -1.0F}));
}

TEST_F(ActionRulesTest, ModifiersThatNobodyAsksForDoNotMatter) {
    press("left_shift", SHIFT);
    tap("mouse_left");
    tap("space", SHIFT);
    update();
    EXPECT_EQ(of("game.fire"), "+-");
    EXPECT_EQ(of("game.dash"), "+-");
}

TEST_F(ActionRulesTest, LettingGoOfTheModifierFirstChangesNothing) {
    press("left_ctrl", CTRL);
    press("s", CTRL);
    update();
    release("left_ctrl");
    update();
    EXPECT_EQ(of("game.save"), "=");
    EXPECT_EQ(axis("game.move"), vec2f{});  // It is still the S of Ctrl+S.
    release("s");
    update();
    EXPECT_EQ(of("game.save"), "-");
}

TEST_F(ActionRulesTest, EveryActionWithTheSameBindingGetsIt) {
    load(R"(return { game = { crouch = "s", slide = "s", move = { axis2 = "w a s d" } } })");
    press("s");
    update();
    update();
    EXPECT_EQ(of("game.crouch"), "=");
    EXPECT_EQ(of("game.slide"), "=");
    EXPECT_EQ(axis("game.move"), (vec2f{0.0F, -1.0F}));
}

TEST_F(ActionRulesTest, WhatIsConsumedIsNoActionUntilTheNextPress) {
    press("space");
    press("w");
    updateConsumed();
    update();
    EXPECT_EQ(of("game.dash"), "");
    EXPECT_EQ(axis("game.move"), vec2f{});
    release("space");
    tap("space");
    release("w");
    press("w");
    update();
    EXPECT_EQ(of("game.dash"), "+-");
    EXPECT_EQ(axis("game.move"), (vec2f{0.0F, 1.0F}));

    // The end of a press cannot be taken from the one who has it.
    press("space");
    update();
    release("space");
    updateConsumed();
    EXPECT_EQ(of("game.dash"), "-");

    // A stick counts again as soon as it is somewhere else.
    release("w");
    axis("pad:lstick", {1.0F, 0.0F});
    updateConsumed();
    update();
    EXPECT_EQ(axis("game.move"), vec2f{});
    axis("pad:lstick", {0.0F, 1.0F});
    update();
    EXPECT_EQ(axis("game.move"), (vec2f{0.0F, 1.0F}));
}

TEST_F(ActionRulesTest, TheEngineComesFirstEverywhere) {
    load(R"(return { engine = { terminal = "ctrl+m" }, game = { map = "m" }, menu = { mute = "m", mix = "ctrl+m" } })");
    tap("m", CTRL);
    update();
    EXPECT_EQ(of("engine.terminal"), "+-");
    const auto menu = Input::i().pushContext("menu", Context::EXCLUSIVE);
    tap("m", CTRL);
    update();
    EXPECT_EQ(of("engine.terminal"), "+-");
    EXPECT_EQ(of("menu.mix"), "");
}

// Rule 4

TEST_F(ActionRulesTest, AnEventIsForAnActionAlsoWhenItsContextIsCovered) {
    const ContextHnd menu = Input::i().pushContext("menu", Context::EXCLUSIVE);
    const auto is_for = [](std::string_view action) {
        Input::i().begin();
        const auto ret = std::ranges::any_of(Input::i().events(), [&](const Event& event) { return Input::i().isFor(event, action); });
        Input::i().update(DT);
        return ret;
    };
    press("space");
    EXPECT_TRUE(is_for("game.dash"));
    EXPECT_FALSE(is_for("game.dash")) << "it is only held now";
    release("space");
    EXPECT_FALSE(is_for("game.dash"));
    tap("space");
    EXPECT_FALSE(is_for("game.fire"));
    tap("s", CTRL);
    EXPECT_TRUE(is_for("game.save"));
    tap("s", CTRL | SHIFT);
    EXPECT_FALSE(is_for("game.save")) << "that is save_all";
    tap("s");
    EXPECT_FALSE(is_for("game.move")) << "no button";

    // The wheel, sticks and triggers are buttons too.
    axis("pad:rt", {1.0F, 0.0F});
    EXPECT_TRUE(is_for("game.fire"));
    axis("pad:rt", {0.9F, 0.0F});
    EXPECT_FALSE(is_for("game.fire"));
    axis("wheel", {1.0F, 0.0F});
    EXPECT_TRUE(is_for("game.jump"));
    tap("space");
    EXPECT_FALSE(is_for("game.jmup"));
    EXPECT_EQ(takeError(), "there is no action \"game.jmup\", did you mean \"game.jump\"?");
}

TEST_F(ActionRulesTest, WhatHasLostItsContextHasToBePressedAgain) {
    press("space");
    update();
    auto menu = Input::i().pushContext("menu", Context::EXCLUSIVE);
    EXPECT_EQ(of("game.dash"), "");  // At once
    update();
    EXPECT_EQ(of("game.dash"), "-");
    EXPECT_EQ(of("menu.confirm"), "");  // It was not pressed for the menu.

    menu.reset();
    update();
    EXPECT_EQ(of("game.dash"), "");
    release("space");
    press("space");
    update();
    EXPECT_EQ(of("game.dash"), "+=");

    // Away and back between two updates
    game_.reset();
    game_ = Input::i().pushContext("game");
    update();
    EXPECT_EQ(of("game.dash"), "-");
    update();
    EXPECT_EQ(of("game.dash"), "");
}

TEST_F(ActionRulesTest, AnAxisContinuesWithItsContext) {
    press("w");
    update();
    auto menu = Input::i().pushContext("menu", Context::EXCLUSIVE);
    EXPECT_EQ(axis("game.move"), vec2f{});
    update();
    EXPECT_EQ(axis("game.move"), vec2f{});
    EXPECT_EQ(value("menu.scroll"), 1.0F);
    EXPECT_EQ(of("menu.up"), "");
    menu.reset();
    update();
    EXPECT_EQ(axis("game.move"), (vec2f{0.0F, 1.0F}));
}

TEST_F(ActionRulesTest, AnAxisGoesToTheContextOnTopOfIt) {
    press("w");
    press("s", CTRL);  // It belongs to the button that has it, for as long as it is held.
    press("space");
    update();
    auto car = Input::i().pushContext("car");
    update();
    EXPECT_EQ(axis("car.drive"), (vec2f{0.0F, 1.0F}));
    EXPECT_EQ(axis("game.move"), vec2f{});
    EXPECT_EQ(of("car.horn"), "");
    EXPECT_EQ(of("game.dash"), "=");
    car.reset();
    update();
    EXPECT_EQ(axis("game.move"), (vec2f{0.0F, 1.0F}));
}

TEST_F(ActionRulesTest, WhatStartsBehindAnOpenPageStaysBehindIt) {
    const auto page = Input::i().pushContext("ui");
    const auto hud = Input::i().pushContext("hud");
    tap("space");
    update();
    EXPECT_EQ(of("ui.accept"), "+-");
    EXPECT_EQ(of("hud.use"), "");
}

TEST_F(ActionRulesTest, LosingTheFocusReleasesEverything) {
    press("space");
    press("w");
    axis("pad:rt", {1.0F, 0.0F});
    update();
    EXPECT_EQ(of("game.fire"), "+=");
    loseFocus();
    update();
    EXPECT_EQ(of("game.dash"), "-");
    EXPECT_EQ(of("game.fire"), "-");
    EXPECT_EQ(axis("game.move"), vec2f{});
    EXPECT_EQ(value("game.gas"), 0.0F);
    release("space");
    update();
    EXPECT_EQ(of("game.dash"), "");

    // The trigger was held all the time.
    axis("pad:rt", {0.9F, 0.0F});
    update();
    EXPECT_GT(value("game.gas"), 0.8F);
    EXPECT_EQ(of("game.fire"), "");
    axis("pad:rt", {0.0F, 0.0F});
    axis("pad:rt", {0.9F, 0.0F});
    update();
    EXPECT_EQ(of("game.fire"), "+=");
}

// Rule 5

TEST_F(ActionRulesTest, AnActionWithoutItsContextDoesNothing) {
    game_.reset();
    press("space");
    press("w");
    axis("pad:lstick", {1.0F, 0.0F});
    axis("wheel", {1.0F, 0.0F});
    update();
    EXPECT_EQ(of("game.dash"), "");
    EXPECT_EQ(of("game.jump"), "");
    EXPECT_EQ(axis("game.move"), vec2f{});
    EXPECT_EQ(value("game.zoom"), 0.0F);
}

// Rule 6

TEST_F(ActionRulesTest, OnlyTheFirstOfSeveralUpdatesHasTheEvents) {
    press("space");
    press("w");
    axis("wheel", {1.0F, 0.0F});
    Input::i().begin();
    Input::i().update(DT);
    EXPECT_EQ(of("game.dash"), "+=");
    EXPECT_EQ(of("game.jump"), "+-");
    for (int i = 0; i < 3; ++i) {
        if (i > 0) {
            Input::i().begin();
        }
        Input::i().update(DT);
        EXPECT_EQ(of("game.dash"), "=");
        EXPECT_EQ(of("game.jump"), "");
        EXPECT_EQ(axis("game.move"), (vec2f{0.0F, 1.0F}));
        EXPECT_EQ(value("game.zoom"), 0.0F);
    }
}

TEST_F(ActionRulesTest, ATurnWithoutAnUpdateLosesNothing) {
    press("space");
    axis("wheel", {1.0F, 0.0F});
    Input::i().begin();
    EXPECT_EQ(Input::i().events().size(), 2U);
    Input::i().begin();
    EXPECT_EQ(Input::i().events().size(), 0U);
    Input::i().update(DT);
    EXPECT_EQ(of("game.dash"), "+=");
    EXPECT_EQ(of("game.jump"), "+-");
    EXPECT_EQ(value("game.zoom"), 1.0F);

    release("space");
    tap("space");
    Input::i().begin();
    press("space");
    Input::i().begin();
    Input::i().events()[0].consumed = true;
    Input::i().begin();
    Input::i().update(DT);
    EXPECT_EQ(of("game.dash"), "+--");
    EXPECT_FALSE(Input::i().held(sourceOf("space")));
}

TEST_F(ActionRulesTest, AfterATurnTheActionsHaveAllItsUpdates) {
    const auto turn = [](int updates) {
        Input::i().begin();
        for (; updates > 0; --updates) {
            Input::i().update(DT);
        }
        Input::i().end();
    };
    press("space");
    press("w");
    axis("pad:rt", {1.0F, 0.0F});
    axis("wheel", {1.0F, 0.0F});
    turn(0);
    EXPECT_EQ(of("game.dash"), "");
    EXPECT_EQ(value("game.zoom"), 0.0F);
    turn(3);
    EXPECT_EQ(of("game.dash"), "+=");
    EXPECT_EQ(of("game.jump"), "+-");
    EXPECT_EQ(value("game.zoom"), 1.0F);
    EXPECT_EQ(axis("game.move"), (vec2f{0.0F, 1.0F}));
    turn(0);
    EXPECT_EQ(of("game.dash"), "=");
    EXPECT_EQ(of("game.jump"), "");
    EXPECT_EQ(value("game.zoom"), 0.0F);
    EXPECT_EQ(value("game.gas"), 1.0F);
    EXPECT_EQ(axis("game.move"), (vec2f{0.0F, 1.0F}));

    // The context goes away in the middle of it.
    release("space");
    tap("space");
    Input::i().begin();
    Input::i().update(DT);
    game_.reset();
    Input::i().update(DT);
    Input::i().end();
    EXPECT_EQ(of("game.dash"), "--");
    EXPECT_EQ(axis("game.move"), vec2f{});
}

// Rule 7

TEST_F(ActionRulesTest, AKeyAndATriggerCanBeOneAxis) {
    load(R"(return { game = { drive = { axis = "e pad:rt" } } })");
    const auto game = Input::i().pushContext("game");
    axis("pad:rt", {0.6F, 0.0F});
    update();
    const f32 before = value("game.drive");
    EXPECT_GT(before, 0.0F);
    Input::i().update(DT);
    Input::i().end();
    EXPECT_EQ(value("game.drive"), before);

    Input::i().begin();
    Input::i().end();
    EXPECT_EQ(value("game.drive"), before);
}

// Rule 7
TEST_F(ActionRulesTest, WhatRepeatsIsPressedAgainAtTheSameTimes) {
    const auto menu = Input::i().pushContext("menu", Context::EXCLUSIVE);
    for (const auto* const source : {"w", "mouse_right", "pad:up"}) {
        for (const u32 rate : {30U, 60U, 240U, 7U}) {
            const f32 dt = 1.0F / as<f32>(rate);
            press(source);
            std::vector<f32> times;
            for (u32 i = 0; i < 2 * rate; ++i) {
                push(EventType::REPEAT, source);  // Of the system, that is another speed.
                update(dt);
                times.insert(times.end(), Input::i().action("menu.up").presses, as<f32>(i) * dt);
            }
            ASSERT_GT(times.size(), 12U);
            EXPECT_EQ(times[0], 0.0F);
            EXPECT_GT(times[1], 0.399F) << source << " " << rate;
            for (usize i = 1; i < times.size(); ++i) {
                EXPECT_NEAR(times[i], 0.4F + (as<f32>(i - 1) * 0.08F) + (dt / 2.0F), (dt / 2.0F) + 0.001F) << source << " " << rate;
            }
            release(source);
            update(dt);
            EXPECT_EQ(of("menu.up"), "-");
            update(1.0F);
            EXPECT_EQ(of("menu.up"), "");
        }
    }

    // Others do not.
    press("space");
    update();
    update(10.0F);
    EXPECT_EQ(of("menu.confirm"), "=");
}

// Sticks, triggers and the wheel are buttons too.

TEST_F(ActionRulesTest, ADirectionOfAStickDoesNotFlicker) {
    const std::array<std::pair<f32, std::string>, 7> steps = {{{0.5F, ""}, {0.51F, "+="}, {0.41F, "="}, {0.51F, "="}, {0.39F, "-"}, {0.49F, ""}, {1.0F, "+="}}};
    for (const auto& [y, expected] : steps) {
        axis("pad:rstick", {0.3F, y});
        update();
        EXPECT_EQ(of("game.look_up"), expected) << y;
    }
    axis("pad:rstick", {0.0F, -1.0F});
    axis("pad:rstick", {0.0F, 1.0F});
    update();
    EXPECT_EQ(of("game.look_up"), "+-=");
}

TEST_F(ActionRulesTest, AFineWheelNeedsAWholeTurn) {
    for (int i = 0; i < 36; ++i) {
        axis("wheel", {1.0F / 12.0F, 0.0F});  // 12 of them are a bit less than 1.
        update();
        EXPECT_EQ(of("game.jump"), i % 12 == 11 ? "+-" : "") << i;
    }
    axis("wheel", {0.9F, 0.0F});
    axis("wheel", {-0.1F, 0.0F});
    axis("wheel", {0.9F, 0.0F});
    update();
    EXPECT_EQ(of("game.jump"), "");  // Turning back starts again.
    axis("wheel", {3.0F, 0.0F});
    update();
    EXPECT_EQ(of("game.jump"), "+++---");
    axis("wheel", {1e30F, 0.0F});
    update();
    EXPECT_EQ(Input::i().action("game.jump").presses, 100U);  // Nobody turns it further than that.
}

TEST_F(ActionRulesTest, KeysThatSDLDoesNotKnowNeverMix) {
    load(R"(return { game = { a = "system_key:200", b = "system_key:201" } })");
    press("system_key:200");
    press("system_key:201");
    update();
    EXPECT_EQ(of("game.a"), "+=");
    EXPECT_EQ(of("game.b"), "+=");
    release("system_key:201");
    update();
    EXPECT_EQ(of("game.a"), "=");
    EXPECT_EQ(of("game.b"), "-");
    release("system_key:200");
    update();
    EXPECT_EQ(of("game.a"), "-");
}

// Contexts

TEST_F(ActionRulesTest, AContextIsThereAsLongAsAnyOfItsHandles) {
    auto a = Input::i().pushContext("menu", Context::EXCLUSIVE);
    auto b = Input::i().pushContext("menu");
    press("space");
    update();
    EXPECT_EQ(of("menu.confirm"), "+=");
    b = std::move(a);  // The first one stays, the second one goes.
    update();
    EXPECT_EQ(of("menu.confirm"), "=");
    b = {};
    update();
    EXPECT_EQ(of("menu.confirm"), "-");
    release("space");
    press("space");
    update();
    EXPECT_EQ(of("game.dash"), "+=");
}

TEST_F(ActionRulesTest, AHandleCanStayLongerThanTheInput) {
    const ContextHnd late = Input::i().pushContext("menu");
    const ContextHnd nobody;
    Input* const input = std::exchange(Input::instance_, nullptr);
    {
        const ContextHnd gone = std::move(const_cast<ContextHnd&>(late));
    }
    Input::instance_ = input;
    EXPECT_EQ(late.id_, 0U);
}

TEST_F(ActionRulesTest, AnUpdateTakesNoMemory) {
    if constexpr (!COUNTS_ALLOCATIONS) {
        GTEST_SKIP() << "only debug builds count";
    }
    const Source space = sourceOf("space");
    u32 before = 0;
    for (int i = 0; i < 20; ++i) {
        if (i == 10) {
            before = threadAllocations();  // By now it has all that it needs.
        }
        Input::i().push({.type = EventType::PRESS, .source = space});
        Input::i().push({.type = EventType::AXIS, .source = Source::WHEEL, .value = {2.0F, 0.0F}});
        Input::i().push({.type = EventType::AXIS, .source = Source::PAD_LSTICK, .value = {0.5F, as<f32>(i % 2)}});
        update();
        ASSERT_TRUE(Input::i().action("game.dash").pressed());
        Input::i().push({.type = EventType::RELEASE, .source = space});
        update();
        ASSERT_TRUE(Input::i().action("game.dash").released());
    }
    EXPECT_EQ(threadAllocations(), before);
}
