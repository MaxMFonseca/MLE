#pragma once

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "Binding.h"
#include "mle/core/Result.h"

namespace mle {
class Lua;
}  // namespace mle

namespace mle::input {
/// An action as a Lua file describes it.
struct Definition {
    ActionType type = ActionType::BUTTON;
    std::vector<Binding> bindings{};  ///< None when there was a mistake in it.
    f32 deadzone = 0.2F;              ///< Only for axes: sticks and triggers rest up to here.
    bool repeats = false;             ///< Only for buttons.
    std::string module{};             ///< The first file that has it. That is its place in a list.
};
using Definitions = std::map<std::string, Definition, std::less<>>;  // "game.dash"

/// Adds the actions of a module, and replaces those that are there already. Every mistake in it is in the log, and harms nothing else: the
/// action is there without keys, or stays the one from the module before. A mod with a mistake counts as if it had not changed the file.
/// An error only when there is no such file, or none that works.
///
/// return {
///     game = {                                                       -- A context
///         dash = "space, pad:a",
///         zoom = { axis = "minus equals, wheel" },
///         move = { axis2 = "w a s d, pad:lstick", deadzone = 0.1 },
///     },
///     menu = { up = { "w, up, pad:lstick_up", repeats = true } },
/// }
Result readActions(Lua& lua, const std::string& module, Definitions& out);
}  // namespace mle::input
