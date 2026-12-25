#include <string>
#include <string_view>

#include "TestUtils.h"
#include "mle/input/Binding.h"

using input::ActionType;

namespace {
/// What parseBindings() makes of a text, or its message.
std::string read(std::string_view text, ActionType type = ActionType::BUTTON) {
    const auto bindings_r = input::parseBindings(text, type);
    return bindings_r.has_value() ? toString(*bindings_r) : bindings_r.error();
}
}  // namespace

TEST(Binding, EveryTextIsWrittenTheSameWay) {
    EXPECT_EQ(read("space"), "space");
    EXPECT_EQ(read("  Space ,SHIFT + Ctrl+s,pad:A"), "space, ctrl+shift+s, pad:a");
    EXPECT_EQ(read("w a  s d,PAD:lstick", ActionType::AXIS2), "w a s d, pad:lstick");
    EXPECT_EQ(read("shift+wheel, pad:lt pad:rt, pad:rt", ActionType::AXIS), "shift+wheel, pad:lt pad:rt, pad:rt");
    EXPECT_EQ(read("wheel_up, pad:lt, system_key:38"), "wheel_up, pad:lt, system_key:38");
    EXPECT_EQ(read("mouse, left_shift right_shift left_ctrl right_ctrl", ActionType::AXIS2), "mouse, left_shift right_shift left_ctrl right_ctrl");
}

TEST(Binding, NoneIsAnEmptySlot) {
    EXPECT_EQ(read("none"), "none");
    EXPECT_EQ(read("none, space"), "none, space");
    EXPECT_EQ(read("space, none, none"), "space");
    EXPECT_EQ(read("none", ActionType::AXIS2), "none");
    EXPECT_FALSE(input::Binding{}.uses(input::Source::NONE));
}

TEST(Binding, AMistakeSaysWhatWouldBeRight) {
    EXPECT_EQ(read("spcae"), "there is no key or button \"spcae\", did you mean \"space\"?");
    EXPECT_EQ(read("a, pad:q9q9"), "there is no key or button \"pad:q9q9\"");
    EXPECT_EQ(read("ctrl"), "\"ctrl\" is two keys, left_ctrl and right_ctrl");
    EXPECT_EQ(read("a+b"), "only shift, ctrl, alt and super can be in front of a +, not \"a\"");
    for (const auto* const text : {"", "a,", "a b", "ctrl+", "wheel", "pad:lstick", "mouse", "ctrl+none"}) {
        EXPECT_TRUE(read(text).starts_with("expected one key or button, got ")) << text << ": " << read(text);
    }
    for (const auto* const text : {"a", "a b c", "pad:lstick", "wheel_up wheel_down", "none a"}) {
        EXPECT_TRUE(read(text, ActionType::AXIS).starts_with("expected two keys for minus and plus, a trigger or the wheel, got ")) << text;
    }
    for (const auto* const text : {"w a s", "wheel", "pad:lstick pad:rstick", "pad:lt", "w a s d f"}) {
        EXPECT_TRUE(read(text, ActionType::AXIS2).starts_with("expected four keys for up, left, down and right, a stick or the mouse, got ")) << text;
    }
}

TEST(Binding, TheLabelIsForThePlayer) {
    const auto label = [](std::string_view text, ActionType type = ActionType::BUTTON) {
        return input::label(input::parseBindings(text, type).value().front(), SDL_GAMEPAD_TYPE_PS5);
    };
    EXPECT_EQ(label("super+shift+alt+ctrl+s"), "Ctrl+Alt+Shift+Super+S");
    EXPECT_EQ(label("w a s d", ActionType::AXIS2), "W A S D");
    EXPECT_EQ(label("pad:a"), "Cross");
    EXPECT_EQ(label("none"), "");
}
