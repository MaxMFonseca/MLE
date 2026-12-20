#include "Source.h"

#include <SDL3/SDL_keyboard.h>
#include <SDL3/SDL_stdinc.h>
#include <spdlog/fmt/fmt.h>

#include <algorithm>
#include <array>
#include <utility>

#include "mle/utils/String.h"

namespace mle::input {
namespace {
constexpr std::string_view PAD_PREFIX = "pad:";
constexpr std::string_view KEY_PREFIX = "key:";
constexpr std::string_view SYSTEM_KEY_PREFIX = "system_key:";
constexpr u32 SYSTEM_KEYS = 0x10000;  // Their codes have 16 bits.

/// Names of sources that follow each other, separated by spaces.
struct Block {
    Source first;
    std::string_view prefix;
    std::string_view names;
};

constexpr std::array BLOCKS = {
    Block{Source::NONE, "", "none"},
    Block{as<Source>(SDL_SCANCODE_A), "",
          "a b c d e f g h i j k l m n o p q r s t u v w x y z 1 2 3 4 5 6 7 8 9 0 enter escape backspace tab space minus equals left_bracket right_bracket "
          "backslash iso_hash semicolon apostrophe grave comma period slash caps_lock f1 f2 f3 f4 f5 f6 f7 f8 f9 f10 f11 f12 print_screen scroll_lock pause "
          "insert home page_up delete end page_down right left down up num_lock"},
    Block{as<Source>(SDL_SCANCODE_KP_DIVIDE), "kp_", "divide multiply minus plus enter 1 2 3 4 5 6 7 8 9 0 period"},
    Block{as<Source>(SDL_SCANCODE_NONUSBACKSLASH), "",
          "iso_backslash application power kp_equals f13 f14 f15 f16 f17 f18 f19 f20 f21 f22 f23 f24 execute help menu select stop again undo cut copy paste "
          "find mute volume_up volume_down"},
    Block{as<Source>(SDL_SCANCODE_KP_COMMA), "",
          "kp_comma kp_equals_as400 international_1 international_2 international_3 international_4 international_5 international_6 international_7 "
          "international_8 international_9 language_1 language_2 language_3 language_4 language_5 language_6 language_7 language_8 language_9 alt_erase "
          "sys_req cancel clear prior return_2 separator out oper clear_again crsel exsel front"},
    Block{as<Source>(SDL_SCANCODE_KP_00), "", "kp_00 kp_000 thousands_separator decimal_separator currency_unit currency_sub_unit"},
    Block{as<Source>(SDL_SCANCODE_KP_LEFTPAREN), "kp_",
          "left_paren right_paren left_brace right_brace tab backspace a b c d e f xor power percent less greater ampersand double_ampersand vertical_bar "
          "double_vertical_bar colon hash space at exclamation mem_store mem_recall mem_clear mem_add mem_subtract mem_multiply mem_divide plus_minus clear "
          "clear_entry binary octal decimal hexadecimal"},
    Block{as<Source>(SDL_SCANCODE_LCTRL), "", "left_ctrl left_shift left_alt left_super right_ctrl right_shift right_alt right_super"},
    Block{as<Source>(SDL_SCANCODE_MODE), "",
          "mode_switch sleep wake channel_up channel_down media_play media_pause media_record media_fast_forward media_rewind media_next_track "
          "media_previous_track media_stop media_eject media_play_pause media_select ac_new ac_open ac_close ac_exit ac_save ac_print ac_properties "
          "ac_search ac_home ac_back ac_forward ac_stop ac_refresh ac_bookmarks soft_left soft_right call end_call"},
    Block{Source::MOUSE_LEFT, "mouse_", "left middle right 4 5 6 7 8"},
    Block{Source::MOUSE, "", "mouse wheel wheel_x wheel_up wheel_down wheel_left wheel_right"},
    Block{Source::PAD_A, PAD_PREFIX,
          "a b x y back guide start l3 r3 lb rb up down left right misc_1 right_paddle_1 left_paddle_1 right_paddle_2 left_paddle_2 touchpad misc_2 misc_3 "
          "misc_4 misc_5 misc_6"},
    Block{Source::PAD_LT, PAD_PREFIX, "lt rt lstick rstick lstick_up lstick_down lstick_left lstick_right rstick_up rstick_down rstick_left rstick_right"},
};

/// What is written on a gamepad where that is not simply the name.
struct PadLabel {
    std::string_view name;
    std::string_view xbox_360;  // Also for all the types that are not here.
    std::string_view xbox_one;
    std::string_view ps3;
    std::string_view ps4;
    std::string_view ps5;
    std::string_view nintendo_switch;
    std::string_view gamecube;
};

constexpr std::array PAD_LABELS = {
    PadLabel{"a", "A", "A", "Cross", "Cross", "Cross", "B", "A"},
    PadLabel{"b", "B", "B", "Circle", "Circle", "Circle", "A", "X"},
    PadLabel{"x", "X", "X", "Square", "Square", "Square", "Y", "B"},
    PadLabel{"y", "Y", "Y", "Triangle", "Triangle", "Triangle", "X", "Y"},
    PadLabel{"back", "Back", "View", "Select", "Share", "Create", "-", "Back"},
    PadLabel{"guide", "Guide", "Xbox", "PS", "PS", "PS", "Home", "Home"},
    PadLabel{"start", "Start", "Menu", "Start", "Options", "Options", "+", "Start"},
    PadLabel{"l3", "Left Stick Press", "Left Stick Press", "L3", "L3", "L3", "Left Stick Press", "Left Stick Press"},
    PadLabel{"r3", "Right Stick Press", "Right Stick Press", "R3", "R3", "R3", "Right Stick Press", "Right Stick Press"},
    PadLabel{"lb", "LB", "LB", "L1", "L1", "L1", "L", "ZL"},
    PadLabel{"rb", "RB", "RB", "R1", "R1", "R1", "R", "Z"},
    PadLabel{"lt", "LT", "LT", "L2", "L2", "L2", "ZL", "L"},
    PadLabel{"rt", "RT", "RT", "R2", "R2", "R2", "ZR", "R"},
    PadLabel{"misc_1", "Misc 1", "Share", "Misc 1", "Misc 1", "Mute", "Capture", "Misc 1"},
};

std::string_view PadLabel::* padColumn(SDL_GamepadType type) {
    switch (type) {
        case SDL_GAMEPAD_TYPE_XBOXONE:
            return &PadLabel::xbox_one;
        case SDL_GAMEPAD_TYPE_PS3:
            return &PadLabel::ps3;
        case SDL_GAMEPAD_TYPE_PS4:
            return &PadLabel::ps4;
        case SDL_GAMEPAD_TYPE_PS5:
            return &PadLabel::ps5;
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
        case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR:
            return &PadLabel::nintendo_switch;
        case SDL_GAMEPAD_TYPE_GAMECUBE:
            return &PadLabel::gamecube;
        default:
            return &PadLabel::xbox_360;
    }
}

/// "wheel_up" becomes "Wheel Up".
std::string title(std::string_view name) {
    std::string text{name};
    bool starts_word = true;
    for (char& c : text) {
        if (c == '_') {
            c = ' ';
        } else if (starts_word && c >= 'a' && c <= 'z') {
            c = as<char>(c - 'a' + 'A');
        }
        starts_word = c == ' ';
    }
    return text;
}

std::string padLabel(std::string_view name, SDL_GamepadType type) {
    if (const auto* const it = std::ranges::find(PAD_LABELS, name, &PadLabel::name); it != PAD_LABELS.end()) {
        return std::string{(*it).*padColumn(type)};
    }
    if (name.starts_with("lstick")) {
        return "Left Stick" + title(name.substr(6));
    }
    if (name.starts_with("rstick")) {
        return "Right Stick" + title(name.substr(6));
    }
    return matchAny(name, "up", "down", "left", "right") ? "D-Pad " + title(name) : title(name);
}

/// Whether the player finds this key by what it does and not by where it is.
bool isFoundByMeaning(SDL_Scancode key) {
    const auto among = [key](SDL_Scancode first, SDL_Scancode last) { return key >= first && key <= last; };
    return among(SDL_SCANCODE_RETURN, SDL_SCANCODE_SPACE) || among(SDL_SCANCODE_CAPSLOCK, SDL_SCANCODE_NUMLOCKCLEAR) || key == SDL_SCANCODE_APPLICATION ||
           among(SDL_SCANCODE_F13, SDL_SCANCODE_F24) || among(SDL_SCANCODE_LCTRL, SDL_SCANCODE_RGUI);
}

/// Where the keyboard of the USA has a key that writes nothing. Space is one of them too.
SDL_Scancode usualPlace(SDL_Keycode key) {
    switch (key) {
        case SDLK_RETURN:
            return SDL_SCANCODE_RETURN;
        case SDLK_ESCAPE:
            return SDL_SCANCODE_ESCAPE;
        case SDLK_BACKSPACE:
            return SDL_SCANCODE_BACKSPACE;
        case SDLK_TAB:
            return SDL_SCANCODE_TAB;
        case SDLK_SPACE:
            return SDL_SCANCODE_SPACE;
        case SDLK_DELETE:
            return SDL_SCANCODE_DELETE;
        default:
            return (key & SDLK_SCANCODE_MASK) != 0 ? as<SDL_Scancode>(key & ~SDLK_SCANCODE_MASK) : SDL_SCANCODE_UNKNOWN;
    }
}

bool isOnKeypad(Source key) {
    return std::string_view{SDL_GetScancodeName(as<SDL_Scancode>(key))}.starts_with("Keypad");
}

/// The character on a key that writes.
std::string characterLabel(SDL_Scancode scancode) {
    // Accents wait for a letter, and SDL does not say which one it is. With Shift such a key can have a character, "°" on the German one for ^.
    for (const auto& [mods, as_event] : {std::pair{SDL_KMOD_NONE, true}, {SDL_KMOD_NONE, false}, {SDL_KMOD_SHIFT, false}}) {
        const SDL_Keycode key = SDL_GetKeyFromScancode(scancode, mods, as_event);
        if (key <= SDLK_SPACE || (key & (SDLK_SCANCODE_MASK | SDLK_EXTENDED_MASK)) != 0) {
            continue;
        }
        // SDL names it by the character with Shift. That is only right for the same letter: Italians have a key "à", and with Shift it writes "°".
        const std::string name = SDL_GetKeyName(key);
        const std::string plain = toUtf8(std::u32string(1, as<char32>(key)));
        const bool same_letter = key < 0x80 || as<u8>(name.front()) < 0x80 || SDL_strcasecmp(name.c_str(), plain.c_str()) == 0;
        return same_letter ? name : plain;
    }
    return "Accent";
}

std::string keyLabel(Source source) {
    if (source >= Source::SYSTEM_KEY) {
        return name(source);
    }
    const auto scancode = as<SDL_Scancode>(source);
    const SDL_Keycode of_layout = SDL_GetKeyFromScancode(scancode, SDL_KMOD_NONE, true);
    const bool is_there = keySource(source, of_layout) == source;  // Or else another key is this one now.
    const bool writes = (scancode >= SDL_SCANCODE_A && scancode <= SDL_SCANCODE_0) || (scancode >= SDL_SCANCODE_MINUS && scancode <= SDL_SCANCODE_SLASH);
    if (is_there && (writes || scancode == SDL_SCANCODE_NONUSBACKSLASH)) {
        return characterLabel(scancode);
    }
    std::string_view text = SDL_GetScancodeName(scancode);
    // The layout calls a key of the keypad "1" or "End", like the ones elsewhere on the keyboard.
    if (is_there && !isOnKeypad(source)) {
        const std::string_view name_there = SDL_GetKeyName(of_layout);
        text = name_there.empty() ? text : name_there;
    }
    if (text == "Return") {
        return "Enter";
    }
    if (text == "ModeSwitch") {
        return "AltGr";
    }
    if (text.ends_with(" GUI")) {
        return title(name(source));
    }
    return text.empty() ? name(source) : std::string{text};
}
}  // namespace

std::string name(Source source) {
    const u32 code = std::to_underlying(source);
    for (const auto& [first, prefix, names] : BLOCKS) {
        const auto words = split(names, ' ');
        if (const usize i = code - std::to_underlying(first); source >= first && i < words.size()) {
            return fmt::format("{}{}", prefix, words[i]);
        }
    }
    return source >= Source::SYSTEM_KEY ? fmt::format("{}{}", SYSTEM_KEY_PREFIX, code - std::to_underlying(Source::SYSTEM_KEY))
                                        : fmt::format("{}{}", KEY_PREFIX, code);
}

std::optional<Source> sourceFrom(std::string_view name) {
    for (const auto& [first, prefix, names] : BLOCKS) {
        if (name.starts_with(prefix)) {
            const auto words = split(names, ' ');
            if (const auto it = std::ranges::find(words, name.substr(prefix.size())); it != words.end()) {
                return as<Source>(std::to_underlying(first) + as<u32>(it - words.begin()));
            }
        }
    }

    const bool system_key = name.starts_with(SYSTEM_KEY_PREFIX);
    if (!system_key && !name.starts_with(KEY_PREFIX)) {
        return std::nullopt;
    }
    const auto code_r = strTo<u32>(name.substr(system_key ? SYSTEM_KEY_PREFIX.size() : KEY_PREFIX.size()));
    if (!code_r.has_value() || *code_r >= (system_key ? SYSTEM_KEYS : SDL_SCANCODE_COUNT)) {
        return std::nullopt;
    }
    return as<Source>(system_key ? std::to_underlying(Source::SYSTEM_KEY) + *code_r : *code_r);
}

std::vector<std::string> names() {
    std::vector<std::string> ret;
    for (const auto& [first, prefix, names] : BLOCKS) {
        for (const auto word : split(names, ' ')) {
            ret.push_back(fmt::format("{}{}", prefix, word));
        }
    }
    return ret;
}

Source keySource(Source place, SDL_Keycode meaning) {
    const SDL_Scancode usual = usualPlace(meaning);
    // Of the keypad SDL says "Home" or "7", see SDL_HINT_KEYCODE_OPTIONS.
    return isFoundByMeaning(usual) && !isOnKeypad(place) ? as<Source>(usual) : place;
}

std::string label(Source source, SDL_GamepadType pad) {
    if (isKey(source)) {
        return keyLabel(source);
    }
    const std::string text = name(source);
    return isPad(source) ? padLabel(std::string_view{text}.substr(PAD_PREFIX.size()), pad) : title(text);
}

std::string_view padKind(SDL_GamepadType pad) {
    const auto column = padColumn(pad);
    if (column == &PadLabel::ps3 || column == &PadLabel::ps4 || column == &PadLabel::ps5) {
        return "playstation";
    }
    return column == &PadLabel::nintendo_switch || column == &PadLabel::gamecube ? "nintendo" : "xbox";
}
}  // namespace mle::input
