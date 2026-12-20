#include <SDL3/SDL_keyboard.h>

#include <initializer_list>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "SourceOf.h"
#include "TestUtils.h"
#include "mle/input/Source.h"

using input::Source;
using input::sourceFrom;

namespace {
Source operator+(Source source, u32 i) {
    return as<Source>(std::to_underlying(source) + i);
}

using Ranges = std::initializer_list<std::pair<Source, Source>>;

std::vector<Source> all(Ranges ranges) {
    std::vector<Source> ret;
    for (const auto& [first, last] : ranges) {
        for (Source i = first; i <= last; i = i + 1) {
            ret.push_back(i);
        }
    }
    return ret;
}

constexpr std::pair PAD_BUTTONS{Source::PAD_A, as<Source>(std::to_underlying(Source::PAD_A) + SDL_GAMEPAD_BUTTON_COUNT - 1)};
constexpr std::pair PAD_AXES{Source::PAD_LT, Source::PAD_RSTICK_RIGHT};

std::string label(std::string_view name, SDL_GamepadType pad = SDL_GAMEPAD_TYPE_UNKNOWN) {
    return input::label(sourceOf(name), pad);
}
}  // namespace

TEST(Source, EveryNameLeadsBackToItsSource) {
    std::map<std::string, Source> seen;
    for (const Source source : all({{Source::NONE, as<Source>(SDL_SCANCODE_COUNT - 1)},
                                    {Source::MOUSE_LEFT, Source::MOUSE_8},
                                    {Source::MOUSE, Source::WHEEL_RIGHT},
                                    PAD_BUTTONS,
                                    PAD_AXES,
                                    {Source::SYSTEM_KEY, Source::SYSTEM_KEY + 300},
                                    {Source::SYSTEM_KEY + 0xFFFF, Source::SYSTEM_KEY + 0xFFFF}})) {
        const auto name = input::name(source);
        const auto [other, is_new] = seen.emplace(name, source);
        EXPECT_TRUE(is_new) << name << " is " << std::to_underlying(other->second) << " and " << std::to_underlying(source);
        EXPECT_EQ(sourceFrom(name), source) << name;
        // They stand between commas, spaces and plus signs in bindings.
        EXPECT_EQ(name.find_first_of(", +"), std::string::npos) << name;
    }
}

TEST(Source, EveryKeyThatSDLKnowsHasAName) {
    for (int i = 0; i < SDL_SCANCODE_COUNT; ++i) {
        const auto name = input::name(as<Source>(i));
        if (*SDL_GetScancodeName(as<SDL_Scancode>(i)) != '\0') {
            EXPECT_FALSE(name.starts_with("key:")) << SDL_GetScancodeName(as<SDL_Scancode>(i)) << " is only " << name;
        }
    }
}

TEST(Source, NamesAreThoseOfTheKey) {
    const std::vector<std::pair<std::string_view, SDL_Scancode>> keys = {
        {"a", SDL_SCANCODE_A},
        {"z", SDL_SCANCODE_Z},
        {"0", SDL_SCANCODE_0},
        {"enter", SDL_SCANCODE_RETURN},
        {"minus", SDL_SCANCODE_MINUS},
        {"equals", SDL_SCANCODE_EQUALS},
        {"grave", SDL_SCANCODE_GRAVE},
        {"caps_lock", SDL_SCANCODE_CAPSLOCK},
        {"f1", SDL_SCANCODE_F1},
        {"f12", SDL_SCANCODE_F12},
        {"left", SDL_SCANCODE_LEFT},
        {"num_lock", SDL_SCANCODE_NUMLOCKCLEAR},
        {"kp_1", SDL_SCANCODE_KP_1},
        {"kp_period", SDL_SCANCODE_KP_PERIOD},
        {"f13", SDL_SCANCODE_F13},
        {"volume_down", SDL_SCANCODE_VOLUMEDOWN},
        {"front", SDL_SCANCODE_FRONT},
        {"currency_sub_unit", SDL_SCANCODE_CURRENCYSUBUNIT},
        {"kp_f", SDL_SCANCODE_KP_F},
        {"kp_hexadecimal", SDL_SCANCODE_KP_HEXADECIMAL},
        {"left_ctrl", SDL_SCANCODE_LCTRL},
        {"right_super", SDL_SCANCODE_RGUI},
        {"mode_switch", SDL_SCANCODE_MODE},
        {"end_call", SDL_SCANCODE_ENDCALL},
    };
    for (const auto& [name, scancode] : keys) {
        EXPECT_EQ(sourceFrom(name), as<Source>(scancode)) << name;
    }
    EXPECT_EQ(sourceFrom("escape"), Source::ESCAPE);
    EXPECT_EQ(sourceFrom("mouse_left"), Source::MOUSE_LEFT);
    EXPECT_EQ(sourceFrom("mouse_8"), Source::MOUSE_8);
    EXPECT_EQ(sourceFrom("wheel_x"), Source::WHEEL_X);
    EXPECT_EQ(sourceFrom("wheel_right"), Source::WHEEL_RIGHT);
    EXPECT_EQ(sourceFrom("pad:a"), Source::PAD_A);
    EXPECT_EQ(sourceFrom("pad:misc_6"), Source::PAD_A + SDL_GAMEPAD_BUTTON_MISC6);
    EXPECT_EQ(sourceFrom("pad:lstick"), Source::PAD_LSTICK);
    EXPECT_EQ(sourceFrom("pad:rstick_right"), Source::PAD_RSTICK_RIGHT);
}

TEST(Source, WrongNamesAreNoSource) {
    for (const std::string_view name : {"",
                                        " ",
                                        "A",
                                        "spce",
                                        "a ",
                                        " a",
                                        "a b",
                                        "pad:",
                                        "pad:spce",
                                        "pad:pad:a",
                                        "kp_",
                                        "key:",
                                        "key:512",
                                        "key:-1",
                                        "key:4x",
                                        "system_key:",
                                        "system_key:65536",
                                        "system_key:99999999999",
                                        "f0",
                                        "f25"}) {
        EXPECT_FALSE(sourceFrom(name).has_value()) << "'" << name << "'";
    }
}

TEST(Source, KeysAreLabeledLikeTheKeyboard) {
    // Without a window SDL has the layout of the USA.
    EXPECT_EQ(label("w"), "W");
    EXPECT_EQ(label("grave"), "`");
    EXPECT_EQ(label("enter"), "Enter");
    EXPECT_EQ(label("left_super"), "Left Super");  // SDL says "Left GUI"
    EXPECT_EQ(label("space"), "Space");
    EXPECT_EQ(label("f3"), "F3");
    EXPECT_EQ(label("kp_7"), "Keypad 7");  // And not Home, which it is without Num Lock.
    EXPECT_EQ(label("key:400"), "key:400");
    EXPECT_EQ(label("system_key:38"), "system_key:38");
}

TEST(Source, GamepadsAreLabeledLikeTheirType) {
    EXPECT_EQ(label("pad:a", SDL_GAMEPAD_TYPE_XBOX360), "A");
    EXPECT_EQ(label("pad:a", SDL_GAMEPAD_TYPE_PS5), "Cross");
    EXPECT_EQ(label("pad:a", SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO), "B");
    EXPECT_EQ(label("pad:start", SDL_GAMEPAD_TYPE_XBOXONE), "Menu");
    EXPECT_EQ(label("pad:start", SDL_GAMEPAD_TYPE_PS4), "Options");
    EXPECT_EQ(label("pad:lt", SDL_GAMEPAD_TYPE_PS3), "L2");
    EXPECT_EQ(label("pad:lt", SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR), "ZL");
    EXPECT_EQ(label("pad:rt", SDL_GAMEPAD_TYPE_UNKNOWN), "RT");
    EXPECT_EQ(label("pad:up", SDL_GAMEPAD_TYPE_PS5), "D-Pad Up");
    EXPECT_EQ(label("pad:rstick_left", SDL_GAMEPAD_TYPE_PS5), "Right Stick Left");
}

TEST(Source, FaceButtonsAreLabeledLikeSDLKnowsThem) {
    const std::map<SDL_GamepadButtonLabel, std::string> labels = {
        {SDL_GAMEPAD_BUTTON_LABEL_A, "A"},           {SDL_GAMEPAD_BUTTON_LABEL_B, "B"},
        {SDL_GAMEPAD_BUTTON_LABEL_X, "X"},           {SDL_GAMEPAD_BUTTON_LABEL_Y, "Y"},
        {SDL_GAMEPAD_BUTTON_LABEL_CROSS, "Cross"},   {SDL_GAMEPAD_BUTTON_LABEL_CIRCLE, "Circle"},
        {SDL_GAMEPAD_BUTTON_LABEL_SQUARE, "Square"}, {SDL_GAMEPAD_BUTTON_LABEL_TRIANGLE, "Triangle"},
    };
    for (int type = 0; type < SDL_GAMEPAD_TYPE_COUNT; ++type) {
        for (u32 button = SDL_GAMEPAD_BUTTON_SOUTH; button <= SDL_GAMEPAD_BUTTON_NORTH; ++button) {
            const auto pad = as<SDL_GamepadType>(type);
            const auto known = labels.find(SDL_GetGamepadButtonLabelForType(pad, as<SDL_GamepadButton>(button)));
            if (known != labels.end()) {
                EXPECT_EQ(input::label(Source::PAD_A + button, pad), known->second) << "type " << type;
            }
        }
    }
}

TEST(Source, NoTwoButtonsOfAGamepadHaveTheSameLabel) {
    for (int type = 0; type < SDL_GAMEPAD_TYPE_COUNT; ++type) {
        std::map<std::string, std::string> seen;
        for (const Source source : all({PAD_BUTTONS, PAD_AXES})) {
            const auto name = input::name(source);
            const auto [other, is_new] = seen.emplace(input::label(source, as<SDL_GamepadType>(type)), name);
            EXPECT_TRUE(is_new) << "type " << type << ": " << other->first << " is " << other->second << " and " << name;
        }
    }
}
