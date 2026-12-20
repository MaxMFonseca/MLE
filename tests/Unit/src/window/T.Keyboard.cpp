#include <SDL3/SDL_events.h>

#include <string>
#include <string_view>
#include <vector>

#include "KeyEvent.h"
#include "TestUtils.h"
#include "mle/core/Threads.h"
#include "mle/input/Input.h"
#include "mle/window/Keyboard.h"

using input::EventType;
using input::KeyModFlagBits;

namespace {
/// What Input gets out of keys of SDL.
std::vector<input::Event> convert(const std::vector<SDL_Event>& events) {
    threads::setCurrent(ThreadRole::MAIN, "main");
    const ServiceScope<Input> input;
    Keyboard keyboard;
    for (const SDL_Event& event : events) {
        keyboard.handle(event.key);
    }
    Input::i().begin();
    return {Input::i().events().begin(), Input::i().events().end()};
}

struct Key {
    SDL_Scancode place;
    SDL_Keycode meaning;
    std::string_view name;
};

void expectNames(const std::vector<Key>& keys) {
    for (const auto& [place, meaning, name] : keys) {
        const auto events = convert({keyEvent(true, place, meaning), keyEvent(false, place, meaning)});
        ASSERT_EQ(events.size(), 2U) << name;
        EXPECT_EQ(input::name(events[0].source), name) << SDL_GetScancodeName(place) << " that means " << SDL_GetKeyName(meaning);
        EXPECT_EQ(events[1].type, EventType::RELEASE);
        EXPECT_EQ(events[1].source, events[0].source);
    }
}

/// "press escape, release escape"
std::string story(const std::vector<input::Event>& events) {
    std::string ret;
    for (const input::Event& event : events) {
        ret += fmt::format("{}{} {}", ret.empty() ? "" : ", ", toLower(enumName(event.type)), event.source);
    }
    return ret;
}
}  // namespace

TEST(Keyboard, AKeyIsItsPlaceAndItsLetter) {
    // On a French keyboard.
    const auto events =
        convert({keyEvent(true, SDL_SCANCODE_W, SDLK_Z, SDL_KMOD_RCTRL | SDL_KMOD_LSHIFT | SDL_KMOD_CAPS), keyEvent(false, SDL_SCANCODE_W, SDLK_Z)});
    ASSERT_EQ(events.size(), 2U);
    EXPECT_EQ(events[0].type, EventType::PRESS);
    EXPECT_EQ(events[0].source, input::sourceFrom("w"));
    EXPECT_EQ(events[0].letter, U'z');
    EXPECT_EQ(events[0].mods, KeyModFlagBits::CTRL | KeyModFlagBits::SHIFT);
    EXPECT_EQ(events[1].type, EventType::RELEASE);
    EXPECT_EQ(events[1].source, input::sourceFrom("w"));
    EXPECT_TRUE(events[1].mods.none());
}

TEST(Keyboard, KeysThatWriteNothingHaveNoLetter) {
    for (const SDL_Keycode key : {SDLK_RETURN, SDLK_DELETE, SDLK_F1, SDLK_LEFT, SDLK_LSHIFT, SDLK_LEFT_TAB, SDLK_UNKNOWN}) {
        const auto events = convert({keyEvent(true, SDL_SCANCODE_A, key)});
        ASSERT_EQ(events.size(), 1U);
        EXPECT_EQ(events[0].letter, U'\0') << key;
    }
}

TEST(Keyboard, AKeyThatSDLDoesNotKnowIsItsCode) {
    const auto unknown = [](bool down, u16 raw) { return keyEvent(down, SDL_SCANCODE_UNKNOWN, SDLK_UNKNOWN, SDL_KMOD_NONE, raw); };
    const auto events = convert({unknown(true, 200), unknown(true, 201), unknown(false, 200)});
    EXPECT_EQ(story(events), "press system_key:200, press system_key:201, release system_key:200");
}

TEST(Keyboard, KeysThatWriteNothingAreWhatTheLayoutSays) {
    // All of these are in layouts and options that come with Linux.
    expectNames({
        {SDL_SCANCODE_CAPSLOCK, SDLK_ESCAPE, "escape"},
        {SDL_SCANCODE_ESCAPE, SDLK_CAPSLOCK, "caps_lock"},
        {SDL_SCANCODE_TAB, SDLK_ESCAPE, "escape"},
        {SDL_SCANCODE_GRAVE, SDLK_ESCAPE, "escape"},
        {SDL_SCANCODE_CAPSLOCK, SDLK_LCTRL, "left_ctrl"},
        {SDL_SCANCODE_CAPSLOCK, SDLK_BACKSPACE, "backspace"},
        {SDL_SCANCODE_CAPSLOCK, SDLK_RETURN, "enter"},
        {SDL_SCANCODE_CAPSLOCK, SDLK_APPLICATION, "application"},
        {SDL_SCANCODE_CAPSLOCK, SDLK_SPACE, "space"},
        {SDL_SCANCODE_CAPSLOCK, SDLK_NUMLOCKCLEAR, "num_lock"},
        {SDL_SCANCODE_LGUI, SDLK_LALT, "left_alt"},
        {SDL_SCANCODE_RCTRL, SDLK_RGUI, "right_super"},
        {SDL_SCANCODE_NUMLOCKCLEAR, SDLK_TAB, "tab"},
        {SDL_SCANCODE_B, SDLK_BACKSPACE, "backspace"},
        {SDL_SCANCODE_F13, SDLK_PRINTSCREEN, "print_screen"},
        {SDL_SCANCODE_UNDO, SDLK_F14, "f14"},
        {SDL_SCANCODE_INSERT, SDLK_DELETE, "delete"},
    });
}

TEST(Keyboard, KeysThatWriteAreTheirPlace) {
    expectNames({
        {SDL_SCANCODE_Q, SDLK_A, "q"},
        {SDL_SCANCODE_1, SDLK_AMPERSAND, "1"},
        {SDL_SCANCODE_APOSTROPHE, 0xE4, "apostrophe"},  // ä
        {SDL_SCANCODE_SEMICOLON, SDLK_O, "semicolon"},
        {SDL_SCANCODE_INTERNATIONAL1, SDLK_BACKSLASH, "international_1"},
        {SDL_SCANCODE_RCTRL, SDLK_SLASH, "right_ctrl"},  // On the ThinkPads of Brazil
        {SDL_SCANCODE_SPACE, SDLK_SPACE, "space"},
        {SDL_SCANCODE_EQUALS, SDLK_UNKNOWN, "equals"},  // An accent
    });
}

TEST(Keyboard, AltGrIsItsPlace) {
    expectNames({
        {SDL_SCANCODE_RALT, SDLK_MODE, "right_alt"},
        {SDL_SCANCODE_CAPSLOCK, SDLK_MODE, "caps_lock"},
        {SDL_SCANCODE_NONUSBACKSLASH, SDLK_LEVEL5_SHIFT, "iso_backslash"},
        {SDL_SCANCODE_RGUI, SDLK_MULTI_KEY_COMPOSE, "right_super"},
    });
}

TEST(Keyboard, TheKeypadIsTheSameWithoutNumLock) {
    // SDL calls its keys like the others that do the same.
    expectNames({
        {SDL_SCANCODE_KP_7, SDLK_7, "kp_7"},
        {SDL_SCANCODE_KP_7, SDLK_HOME, "kp_7"},
        {SDL_SCANCODE_KP_PERIOD, SDLK_DELETE, "kp_period"},
        {SDL_SCANCODE_KP_ENTER, SDLK_RETURN, "kp_enter"},
        {SDL_SCANCODE_KP_EQUALS, SDLK_EQUALS, "kp_equals"},
        {SDL_SCANCODE_KP_COMMA, SDLK_COMMA, "kp_comma"},
        {SDL_SCANCODE_KP_TAB, SDLK_TAB, "kp_tab"},
        {SDL_SCANCODE_KP_SPACE, SDLK_SPACE, "kp_space"},
    });
}

TEST(Keyboard, AKeyIsTheSameUntilItIsReleased) {
    SDL_Event repeat = keyEvent(true, SDL_SCANCODE_CAPSLOCK, SDLK_CAPSLOCK);
    repeat.key.repeat = true;
    // The player changes the layout while the key is down.
    const auto events = convert({keyEvent(true, SDL_SCANCODE_CAPSLOCK, SDLK_ESCAPE), repeat, keyEvent(false, SDL_SCANCODE_CAPSLOCK, SDLK_CAPSLOCK),
                                 keyEvent(true, SDL_SCANCODE_CAPSLOCK, SDLK_CAPSLOCK)});
    EXPECT_EQ(story(events), "press escape, repeat escape, release escape, press caps_lock");
}

TEST(Keyboard, TwoKeysCanBeTheSame) {
    const auto left = [](bool down) { return keyEvent(down, SDL_SCANCODE_LCTRL, SDLK_LCTRL); };
    const auto caps = [](bool down) { return keyEvent(down, SDL_SCANCODE_CAPSLOCK, SDLK_LCTRL); };
    EXPECT_EQ(story(convert({left(true), caps(true), left(false)})), "press left_ctrl, repeat left_ctrl");
    EXPECT_EQ(story(convert({left(true), caps(true), left(false), caps(false)})), "press left_ctrl, repeat left_ctrl, release left_ctrl");
}
