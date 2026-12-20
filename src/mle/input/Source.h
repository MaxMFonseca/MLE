#pragma once

#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_keycode.h>
#include <SDL3/SDL_scancode.h>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "mle/utils/Utils.h"

namespace mle::input {
/// Everything a player can press or move.
///
/// A key that writes something is a place on the keyboard, so WASD is the same four keys on every layout. Those that write nothing, like Escape, Ctrl and F1,
/// are what the layout has made of them: when the player has swapped Escape and Caps Lock, ESCAPE is where Caps Lock is printed. See keySource().
///
/// Only what the engine itself has to say is listed here. The others come from their name: sourceFrom("w").
enum class Source : u32 {
    NONE = 0,

    // Keys are the scancodes of SDL.
    ENTER = SDL_SCANCODE_RETURN,
    ESCAPE = SDL_SCANCODE_ESCAPE,
    BACKSPACE = SDL_SCANCODE_BACKSPACE,
    HOME = SDL_SCANCODE_HOME,
    DEL = SDL_SCANCODE_DELETE,  // DELETE is a macro of Windows
    END = SDL_SCANCODE_END,
    RIGHT = SDL_SCANCODE_RIGHT,
    LEFT = SDL_SCANCODE_LEFT,
    DOWN = SDL_SCANCODE_DOWN,
    UP = SDL_SCANCODE_UP,
    KP_ENTER = SDL_SCANCODE_KP_ENTER,
    KP_1 = SDL_SCANCODE_KP_1,
    KP_PERIOD = SDL_SCANCODE_KP_PERIOD,
    LEFT_CTRL = SDL_SCANCODE_LCTRL,  ///< Then Shift, Alt and Super, and the same four on the right side.
    RIGHT_SUPER = SDL_SCANCODE_RGUI,

    MOUSE_LEFT = SDL_SCANCODE_COUNT,
    MOUSE_MIDDLE,
    MOUSE_RIGHT,
    MOUSE_4,
    MOUSE_8 = MOUSE_4 + 4,

    MOUSE = MOUSE_LEFT + 32,  ///< Its movement in pixels, x and y.
    WHEEL,                    ///< Up is positive, in notches.
    WHEEL_X,                  ///< Right is positive.
    WHEEL_UP,                 ///< The wheel as buttons.
    WHEEL_DOWN,
    WHEEL_LEFT,
    WHEEL_RIGHT,

    PAD_A = MOUSE + 32,   ///< The lower one of the four, whatever is written on it. The other buttons follow in the order of SDL.
    PAD_LT = PAD_A + 32,  ///< The triggers, 0 to 1.
    PAD_RT,
    PAD_LSTICK,  ///< The sticks, x and y from -1 to 1. Up is positive.
    PAD_RSTICK,
    PAD_LSTICK_UP,  ///< The sticks as buttons.
    PAD_LSTICK_DOWN,
    PAD_LSTICK_LEFT,
    PAD_LSTICK_RIGHT,
    PAD_RSTICK_UP,
    PAD_RSTICK_DOWN,
    PAD_RSTICK_LEFT,
    PAD_RSTICK_RIGHT,

    SYSTEM_KEY = 0x10000,  ///< Plus the code of the system, for keys that SDL does not know.
};

[[nodiscard]] constexpr bool isKey(Source source) {
    return source < Source::MOUSE_LEFT || source >= Source::SYSTEM_KEY;
}
[[nodiscard]] constexpr bool isModifier(Source source) {
    return source >= Source::LEFT_CTRL && source <= Source::RIGHT_SUPER;
}
[[nodiscard]] constexpr bool isPad(Source source) {
    return source >= Source::PAD_A && source < Source::SYSTEM_KEY;
}
/// A stick or trigger is somewhere. The wheel and the mouse only tell how far they have moved.
[[nodiscard]] constexpr bool hasPosition(Source source) {
    return source >= Source::PAD_LT && source <= Source::PAD_RSTICK;
}
/// PAD_LSTICK for PAD_LSTICK_UP, WHEEL for WHEEL_DOWN. All others are not a part of something.
[[nodiscard]] constexpr Source whole(Source source) {
    const auto among = [source](Source first, Source last) { return source >= first && source <= last; };
    return among(Source::WHEEL_UP, Source::WHEEL_DOWN)              ? Source::WHEEL
           : among(Source::WHEEL_LEFT, Source::WHEEL_RIGHT)         ? Source::WHEEL_X
           : among(Source::PAD_LSTICK_UP, Source::PAD_LSTICK_RIGHT) ? Source::PAD_LSTICK
           : among(Source::PAD_RSTICK_UP, Source::PAD_RSTICK_RIGHT) ? Source::PAD_RSTICK
                                                                    : source;
}

/// The name in bindings and settings: "a", "kp_1", "mouse_left", "pad:lstick". A key without one is "key:400" or "system_key:38".
[[nodiscard]] std::string name(Source source);
/// The other way round. Nothing when the name is wrong.
[[nodiscard]] std::optional<Source> sourceFrom(std::string_view name);
/// All names, for messages.
[[nodiscard]] std::vector<std::string> names();

/// Which key it is for the game: `place` is the one that is there on the keyboard of the USA, and `meaning` what the layout of the player has there.
/// The keypad, AltGr and keys for media are always their place.
[[nodiscard]] Source keySource(Source place, SDL_Keycode meaning);

/// What is written on it for this player: on a key what the current layout has there, on a gamepad the words and symbols of its type.
[[nodiscard]] std::string label(Source source, SDL_GamepadType pad);
/// Whose symbols are on it: "xbox", "playstation" or "nintendo".
[[nodiscard]] std::string_view padKind(SDL_GamepadType pad);
}  // namespace mle::input

namespace fmt {
template <>
struct formatter<mle::input::Source> : formatter<std::string_view> {
    template <typename FormatContext>
    auto format(mle::input::Source source, FormatContext& ctx) const {
        return formatter<std::string_view>::format(mle::input::name(source), ctx);
    }
};
}  // namespace fmt
