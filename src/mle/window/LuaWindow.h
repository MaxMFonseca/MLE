#pragma once

#include <sol/forward.hpp>

namespace mle {
class Lua;
}  // namespace mle

namespace mle::window {
/// Adds the table `window` to this one, with what a settings page needs of Window. See res/mle/types.lua.
/// Without a window its functions do nothing, for tests.
void addToLua(Lua& lua, sol::table& to);
}  // namespace mle::window
