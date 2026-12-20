#pragma once

#include <SDL3/SDL_gamepad.h>

#include <array>
#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "Event.h"

namespace mle::input {
enum class ActionType : u8 {
    BUTTON,  ///< "space", "ctrl+s", "pad:lstick_up"
    AXIS,    ///< One number: "minus equals" for minus and plus, "pad:lt pad:rt", "wheel"
    AXIS2,   ///< Two numbers: "w a s d" for up, left, down and right, "pad:lstick", "mouse"
};

/// One way to do an action.
struct Binding {
    KeyModFlags mods{};               ///< They have to be held too.
    std::array<Source, 4> sources{};  ///< One, or one for each direction. Without any it is an empty slot, "none".

    [[nodiscard]] bool empty() const { return sources[0] == Source::NONE; }
    /// This source belongs to it. A stick and its directions belong together too.
    [[nodiscard]] bool uses(Source source) const;

    friend bool operator==(const Binding&, const Binding&) = default;
};

/// Reads "space, ctrl+s, pad:a", or says what is wrong with it. There is always at least one binding, even if it is an empty one.
[[nodiscard]] std::expected<std::vector<Binding>, std::string> parseBindings(std::string_view text, ActionType type);
/// The other way round.
[[nodiscard]] std::string toString(std::span<const Binding> bindings);

/// For the player: "Ctrl+S", "W A S D". Nothing for an empty one.
[[nodiscard]] std::string label(const Binding& binding, SDL_GamepadType pad);
}  // namespace mle::input
